// SPDX-License-Identifier: MPL-2.0
// Personal Mac only. The weekly private key never leaves this helper and the login Keychain.
import CryptoKit
import Foundation
import Security
import LocalAuthentication

typealias Key = Curve25519.Signing.PrivateKey
let item: [String: Any] = [
    kSecClass as String: kSecClassGenericPassword,
    kSecAttrService as String: "io.github.dannykim32.dandy-lists",
    kSecAttrAccount as String: "weekly-v1",
    kSecAttrSynchronizable as String: false
]

func fail(_ reason: String) -> Never {
    FileHandle.standardError.write(Data((reason + "\n").utf8))
    exit(1)
}

func weeklyKey(create: Bool) throws -> Key {
    // Do not put up a modal dialog from a background job. Never silently rotate.
    var query = item
    if !create {
        let context = LAContext()
        context.interactionNotAllowed = true
        query[kSecUseAuthenticationContext as String] = context
    }
    query[kSecReturnData as String] = true
    var result: CFTypeRef?
    let status = SecItemCopyMatching(query as CFDictionary, &result)
    if status == errSecSuccess, let bytes = result as? Data {
        return try Key(rawRepresentation: bytes)
    }
    guard create && status == errSecItemNotFound else {
        fail("Weekly key unavailable (\(status)). Check the login Keychain.")
    }
    let key = Key()
    var record = item
    record[kSecValueData as String] = key.rawRepresentation
    record[kSecAttrLabel as String] = "Dandy weekly phishing list"
    let added = SecItemAdd(record as CFDictionary, nil)
    guard added == errSecSuccess else { fail("Cannot create weekly key (\(added)).") }
    return key
}

func sign(_ message: Data, with key: Key) throws -> Data {
    guard message.count <= 2097152,
          message.starts(with: Data("DANDY-SITE-PROTECTION 1\nversion: ".utf8)) else {
        fail("Expected a Dandy list.")
    }
    return try key.signature(for: message)
}

do {
    switch Array(CommandLine.arguments.dropFirst()) {
    case ["setup"]:
        let bytes = try weeklyKey(create: true).publicKey.rawRepresentation
        print("weekly " + bytes.map { String(format: "%02x", $0) }.joined())
    case ["sign"]:
        let message = FileHandle.standardInput.readDataToEndOfFile()
        let signature = try sign(message, with: weeklyKey(create: false))
        FileHandle.standardOutput.write(signature)
    case ["self-test"], ["check"]:
        // self-test never opens the Keychain. check tests access before provisioning GitHub.
        let key = try CommandLine.arguments.last == "check" ? weeklyKey(create: false) : Key()
        let message = Data("DANDY-SITE-PROTECTION 1\nversion: 1\n".utf8)
        let signature = try sign(message, with: key)
        guard key.publicKey.isValidSignature(signature, for: message) else { fail("Signature failed.") }
    default:
        fail("Expected setup, sign, check or self-test.")
    }
} catch {
    fail("Weekly signing failed.")
}
