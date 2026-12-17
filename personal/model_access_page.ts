// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import './settings_page/settings_section.js';

import {CrLitElement, css, html} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {getCss as selectStyle} from 'chrome://resources/cr_elements/md_select_lit.css.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import {getCss as sharedStyle} from './settings_shared_lit.css.js';
import {getSearchManager} from './search_settings.js';
import type {SettingsPlugin} from './settings_main/settings_plugin.js';

const TASK_TABS = 'assistant-tabs';
type Host = 'codex'|'claude';
interface Connection {
  name?: string;
  actions: string;
  expires: number;
}
interface PairingState {
  space?: string;
  name?: string;
  sites?: string[];
  clients?: Partial<Record<Host, Connection>>;
}

class ModelAccessPage extends CrLitElement implements SettingsPlugin {
  static override get styles() {
    return [sharedStyle(), selectStyle(), css`
      #site { max-inline-size: min(50%, 28em); }
      .secondary { overflow-wrap: anywhere; }
    `];
  }
  static override get properties() {
    return {
      state_: {type: Object},
      selectedSite_: {type: String},
      busy_: {type: Boolean},
      message_: {type: String},
    };
  }
  private accessor state_: PairingState = {};
  private accessor selectedSite_: string = '';
  private accessor busy_: boolean = false;
  private accessor message_: string = '';
  private revision_ = 0;

  private refresh_ = async () => {
    const revision = ++this.revision_;
    const state = await sendWithPromise<PairingState>('personalModelSettings');
    if (revision !== this.revision_ || !this.isConnected) {
      return;
    }
    if (state.space !== this.state_.space ||
        (this.selectedSite_ !== TASK_TABS && !state.sites?.includes(this.selectedSite_))) {
      this.selectedSite_ = '';
    }
    this.state_ = state;
  };

  override connectedCallback() {
    super.connectedCallback();
    void this.refresh_();
    window.addEventListener('focus', this.refresh_);
    document.addEventListener('visibilitychange', this.refresh_);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    ++this.revision_;
    window.removeEventListener('focus', this.refresh_);
    document.removeEventListener('visibilitychange', this.refresh_);
  }

  private async change_(host: Host, connected: boolean) {
    if (this.busy_ || !this.state_.space) {
      return;
    }
    this.busy_ = true;
    this.message_ = connected ? 'Revoking access…' : 'Connecting…';
    try {
      const message = await sendWithPromise<string>('personalChangeModelAccess',
          this.state_.space, host, connected ? 'revoke' : 'connect',
          connected ? '' : this.selectedSite_);
      await this.refresh_();
      this.message_ = message || (connected ? 'Access revoked.' :
          'Connected for 7 days. Open a new chat in your assistant.');
    } catch {
      this.message_ = 'Could not update access. Reload Settings and try again.';
    } finally {
      this.busy_ = false;
    }
  }

  override render() {
    return html`<settings-section page-title="Model access"
        class="cr-centered-card-container">
      <div class="cr-row first"><div class="cr-padded-text">
        ${this.state_.name ? `Connect an assistant to use web pages in ${this.state_.name} for seven days.` :
                              'Open these settings in a regular browser space.'}
      </div></div>
      <div class="cr-row">
        <div class="flex cr-padded-text">
          <label for="site">Page actions</label>
          <div id="siteDescription" class="secondary">Assistant tabs let a chat open websites in the background, read pages, fill text and search fields, and click links or buttons using this space’s sign-ins. Choose a listed site to allow clicks only on the current tab at that site.</div>
        </div>
        <select id="site" class="md-select" aria-describedby="siteDescription"
            .value="${this.selectedSite_}"
            @change="${(e: Event) => {
              this.selectedSite_ = (e.target as HTMLSelectElement).value;
            }}">
          <option value="">Read current page</option>
          <option .value="${TASK_TABS}">Browse in assistant tabs</option>
          ${(this.state_.sites ?? []).map(s => html`<option .value="${s}">${s}</option>`)}
        </select>
      </div>
      ${(['codex', 'claude'] as const).map(host => {
        const name = host === 'codex' ? 'Codex' : 'Claude Code';
        const grant = this.state_.clients?.[host];
        return html`<div class="cr-row">
          <div class="flex cr-padded-text">${name}
            <div class="secondary">${grant ?
                `${grant.name ?? 'Paired space'} · ${grant.actions === TASK_TABS ? 'Browse in assistant tabs' : grant.actions ? 'Clicks on ' + grant.actions : 'Read only'} · Until ${new Date(grant.expires * 1000).toLocaleString()}` :
                'Not connected'}</div>
          </div>
          <cr-button id="${host}" aria-label="${(grant ? 'Revoke ' : 'Connect ') + name}"
              ?disabled="${this.busy_ || !this.state_.space}"
              @click="${() => this.change_(host, !!grant)}">
            ${grant ? 'Revoke' : 'Connect'}
          </cr-button>
        </div>`;
      })}
      <div role="status" aria-live="polite" class="cr-row" ?hidden="${!this.message_}">
        ${this.message_}
      </div>
    </settings-section>`;
  }

  async searchContents(query: string) {
    const result = await getSearchManager().search(query, this);
    return result.getSearchResult();
  }
}
customElements.define('personal-model-access-page', ModelAccessPage);
