// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_bridge_transport.h"

#include <unistd.h>

#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/synchronization/atomic_flag.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/sequence_bound.h"
#include "base/threading/thread.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "net/base/io_buffer.h"
#include "net/base/net_errors.h"
#include "net/socket/stream_socket.h"
#include "net/socket/unix_domain_server_socket_posix.h"
#include "net/traffic_annotation/network_traffic_annotation.h"

namespace personal {
namespace {
constexpr size_t kMaxRequestBytes = 64 * 1024;
constexpr size_t kMaxReplyBytes = 2 * 1024 * 1024;
using Cancellation = scoped_refptr<base::RefCountedData<base::AtomicFlag>>;
constexpr net::NetworkTrafficAnnotationTag kLocalRead =
    net::DefineNetworkTrafficAnnotation("personal_local_model_readonly", R"(
      semantics {
        sender: "Dandy local model connection"
        description: "A browser-approved local client queries page content or browser organization and may activate a permitted tab or page control over a Unix socket."
        trigger: "The user approves a one-time client or pairs a local host for seven days."
        data: "Approved tab and folder metadata, bookmark matches, page text, control labels, references and action results."
        destination: LOCAL
      }
      policy {
        cookies_allowed: NO
        setting: "Settings provides revocable seven-day host pairing restricted to one space. The One-time model connection command approves a single client. Site actions require separate permission."
        policy_exception_justification: "An experimental local feature of this personal browser fork."
      })");

// All members and socket callbacks are confined to the dedicated IO thread.
// UI replies are posted back to this exact object's weak pointer, so closing
// it cannot deliver a late result to another connection.
class SocketConnection {
 public:
  SocketConnection(ModelBridgeTransport::Request request,
                   ModelBridgeTransport::Closed closed,
                   Cancellation cancelled,
                   ModelBridgeTransport::Budget budget)
      : request_(std::move(request)),
        closed_(std::move(closed)),
        cancelled_(std::move(cancelled)),
        budget_(budget) {}
  ~SocketConnection() { Close("The local connection closed."); }

  void Start(ModelBridgeTransport::Ready ready,
             base::TimeDelta invitation_lifetime) {
    if (Cancelled()) {
      std::move(ready).Run({}, "The local connection closed.");
      return;
    }
    {
      if (!directory_.CreateUniqueTempDirUnderPath(
              base::FilePath("/private/tmp"), "pc-model-") ||
          !base::SetPosixFilePermissions(directory_.GetPath(), 0700)) {
        std::move(ready).Run(
            {}, "Could not create a private connection directory.");
        return;
      }
    }
    endpoint_ = directory_.GetPath().AppendASCII("bridge.sock");
    listener_ = std::make_unique<net::UnixDomainServerSocket>(
        base::BindRepeating(
            [](const net::UnixDomainServerSocket::Credentials& c) {
              return c.user_id == geteuid();
            }),
        false);
    int result = listener_->BindAndListen(endpoint_.value(), 1);
    {
      if (result != net::OK ||
          !base::SetPosixFilePermissions(endpoint_, 0600)) {
        listener_.reset();
        std::move(ready).Run({},
                             "Could not open the private local connection.");
        return;
      }
    }
    std::move(ready).Run(endpoint_, {});
    ArmTimeout(invitation_lifetime);
    result =
        listener_->Accept(&socket_, base::BindOnce(&SocketConnection::Accepted,
                                                   weak_factory_.GetWeakPtr()));
    if (result != net::ERR_IO_PENDING)
      Accepted(result);
  }

 private:
  bool Cancelled() {
    if (!cancelled_->data.IsSet())
      return false;
    Close("The local connection closed.");
    return true;
  }

  void ArmTimeout(base::TimeDelta delay) {
    timer_.Start(
        FROM_HERE, delay,
        base::BindOnce(&SocketConnection::Close, weak_factory_.GetWeakPtr(),
                       "The local connection expired."));
  }

  void Accepted(int result) {
    if (Cancelled())
      return;
    if (result != net::OK) {
      Close("The local client could not connect.");
      return;
    }
    // No second client can inherit this connection's consent.
    listener_.reset();
    Read();
  }

  void Read() {
    if (Cancelled())
      return;
    if (!socket_)
      return;
    const auto end = input_.find('\n');
    if (!waiting_for_reply_ && !write_ && end != std::string::npos) {
      if (++request_count_ > static_cast<size_t>(budget_) ||
          end > kMaxRequestBytes) {
        Close("The local request limit was reached.");
        return;
      }
      auto message = base::JSONReader::ReadDict(
          std::string_view(input_).substr(0, end), base::JSON_PARSE_RFC);
      if (!message) {
        Close("The local client sent an invalid request.");
        return;
      }
      input_.erase(0, end + 1);
      waiting_for_reply_ = true;
      // Only an assistant navigation may outlive the standard reply timer.
      // Allow room for the browser to return a recoverable loading result.
      const auto* method = message->FindString("method");
      const bool navigation =
          budget_ == ModelBridgeTransport::Budget::kAssistantTabs && method &&
          *method == "open_page";
      constexpr auto kNavigationTimeout =
          base::Milliseconds(ModelBridgeTransport::kMaxNavigationWaitMs) +
          base::Seconds(15);
      ArmTimeout(navigation ? kNavigationTimeout : base::Seconds(90));
      request_.Run(std::move(*message),
                   base::BindPostTaskToCurrentDefault(base::BindOnce(
                       &SocketConnection::Reply, weak_factory_.GetWeakPtr())));
    }
    // Keep a bounded read outstanding while consent or a query is pending.
    // EOF revokes promptly; further frames remain buffered until its reply.
    if (!waiting_for_reply_ && !write_ && input_.empty())
      ArmTimeout(base::Minutes(5));
    if (read_)
      return;
    read_ = base::MakeRefCounted<net::IOBufferWithSize>(8192);
    int result = socket_->Read(read_.get(), read_->size(),
                               base::BindOnce(&SocketConnection::ReadComplete,
                                              weak_factory_.GetWeakPtr()));
    if (result != net::ERR_IO_PENDING)
      ReadComplete(result);
  }

  void ReadComplete(int result) {
    if (Cancelled())
      return;
    if (result <= 0) {
      Close("The local client disconnected.");
      return;
    }
    if (!waiting_for_reply_ && !write_ && input_.empty())
      ArmTimeout(base::Seconds(90));
    input_.append(read_->data(), result);
    read_.reset();
    if (input_.size() > kMaxRequestBytes) {
      Close("The local request was too large.");
      return;
    }
    Read();
  }

  void Reply(base::DictValue reply) {
    if (Cancelled())
      return;
    if (!socket_ || !waiting_for_reply_)
      return;
    auto json = base::WriteJson(reply);
    if (!json || json->size() > kMaxReplyBytes) {
      Close("The local reply exceeded its limit.");
      return;
    }
    waiting_for_reply_ = false;
    json->push_back('\n');
    auto bytes = base::MakeRefCounted<net::StringIOBuffer>(std::move(*json));
    write_ = base::MakeRefCounted<net::DrainableIOBuffer>(bytes, bytes->size());
    Write();
  }

  void Write() {
    if (Cancelled())
      return;
    if (!socket_)
      return;
    int result = socket_->Write(write_.get(), write_->BytesRemaining(),
                                base::BindOnce(&SocketConnection::WriteComplete,
                                               weak_factory_.GetWeakPtr()),
                                kLocalRead);
    if (result != net::ERR_IO_PENDING)
      WriteComplete(result);
  }

  void WriteComplete(int result) {
    if (result <= 0) {
      Close("The local client disconnected.");
      return;
    }
    write_->DidConsume(result);
    if (write_->BytesRemaining()) {
      Write();
      return;
    }
    write_.reset();
    Read();
  }

  void Close(std::string reason) {
    weak_factory_.InvalidateWeakPtrs();
    timer_.Stop();
    listener_.reset();
    socket_.reset();
    read_.reset();
    write_.reset();
    {
      if (directory_.IsValid() && !directory_.Delete())
        LOG(WARNING) << "Could not remove a closed model-connection directory.";
    }
    if (closed_)
      std::move(closed_).Run(std::move(reason));
  }

  ModelBridgeTransport::Request request_;
  ModelBridgeTransport::Closed closed_;
  const Cancellation cancelled_;
  const ModelBridgeTransport::Budget budget_;
  base::ScopedTempDir directory_;
  base::FilePath endpoint_;
  std::unique_ptr<net::UnixDomainServerSocket> listener_;
  std::unique_ptr<net::StreamSocket> socket_;
  scoped_refptr<net::IOBufferWithSize> read_;
  scoped_refptr<net::DrainableIOBuffer> write_;
  std::string input_;
  size_t request_count_ = 0;
  bool waiting_for_reply_ = false;
  base::OneShotTimer timer_;
  base::WeakPtrFactory<SocketConnection> weak_factory_{this};
};
// The thread is started and joined on the same worker sequence. UI teardown
// only queues this owner's destruction; it must never synchronously join IO.
class ConnectionWorker {
 public:
  ConnectionWorker(ModelBridgeTransport::Request request,
                   ModelBridgeTransport::Closed closed,
                   ModelBridgeTransport::Ready ready,
                   Cancellation cancelled,
                   base::TimeDelta invitation_lifetime,
                   ModelBridgeTransport::Budget budget) {
    base::Thread::Options options;
    options.message_pump_type = base::MessagePumpType::IO;
    if (!thread_.StartWithOptions(std::move(options))) {
      std::move(ready).Run({}, "Could not start the local connection.");
      return;
    }
    socket_.emplace(thread_.task_runner(), std::move(request),
                    std::move(closed), std::move(cancelled), budget);
    socket_.AsyncCall(&SocketConnection::Start)
        .WithArgs(std::move(ready), invitation_lifetime);
  }
  ~ConnectionWorker() {
    // Queue socket disposal before Stop queues the IO loop's quit task.
    socket_.Reset();
    thread_.Stop();
  }

 private:
  base::Thread thread_{"PersonalModelIO"};
  base::SequenceBound<SocketConnection> socket_;
};
}  // namespace

class ModelBridgeTransport::State {
 public:
  State(Request request,
        Closed closed,
        Ready ready,
        base::TimeDelta invitation_lifetime,
        Budget budget)
      : worker_(base::ThreadPool::CreateSequencedTaskRunner(
                    {base::MayBlock(), base::WithBaseSyncPrimitives(),
                     base::TaskShutdownBehavior::BLOCK_SHUTDOWN}),
                base::BindPostTaskToCurrentDefault(std::move(request)),
                base::BindPostTaskToCurrentDefault(std::move(closed)),
                base::BindPostTaskToCurrentDefault(std::move(ready)),
                cancelled_,
                invitation_lifetime,
                budget) {}
  ~State() {
    // Revoke queued IO work before asynchronous worker disposal can run.
    // Bytes already handed to the OS by an in-progress write cannot be
    // recalled.
    cancelled_->data.Set();
  }

 private:
  const Cancellation cancelled_ =
      base::MakeRefCounted<base::RefCountedData<base::AtomicFlag>>();
  base::SequenceBound<ConnectionWorker> worker_;
};

ModelBridgeTransport::ModelBridgeTransport(Request request,
                                           Closed closed,
                                           Ready ready,
                                           base::TimeDelta invitation_lifetime,
                                           Budget budget)
    : state_(std::make_unique<State>(std::move(request),
                                     std::move(closed),
                                     std::move(ready),
                                     invitation_lifetime,
                                     budget)) {}
ModelBridgeTransport::~ModelBridgeTransport() = default;
}  // namespace personal
