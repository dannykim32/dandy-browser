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
  here: boolean;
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
      /* The shared Settings card has a 550px floor, wider than a split pane. */
      settings-section.cr-centered-card-container { min-width: 0; }
      .cr-padded-text { overflow-wrap: anywhere; }
      .flex.cr-padded-text { min-inline-size: 0; padding-inline-end: 20px; }
      .row-title { font-size: 1.08em; font-weight: 500; }
      #site { max-inline-size: min(50%, 28em); font-size: inherit; }
      @media (max-width: 560px) {
        .cr-row { flex-wrap: wrap; }
        .flex.cr-padded-text { flex-basis: 100%; padding-inline-end: 0; }
        #site { max-inline-size: 100%; }
        #site, cr-button { margin-block-end: 12px; }
      }
      cr-button + cr-button { margin-inline-start: 8px; }
    `];
  }
  static override get properties() {
    return {
      state_: {type: Object},
      selectedSite_: {type: String},
      changed_: {type: Boolean},
      busy_: {type: Boolean},
      message_: {type: String},
    };
  }
  private accessor state_: PairingState = {};
  private accessor selectedSite_: string = '';
  private accessor changed_: boolean = false;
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
        (this.selectedSite_ && this.selectedSite_ !== TASK_TABS &&
         !state.sites?.includes(this.selectedSite_))) {
      this.changed_ = false;
    }
    if (!this.changed_) {
      const local = Object.values(state.clients ?? {}).filter(c => c.here);
      const mode = local[0]?.actions ?? '';
      this.selectedSite_ = local.every(c => c.actions === mode) &&
          (mode === TASK_TABS || state.sites?.includes(mode)) ? mode : '';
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

  private async change_(host: Host, action: 'connect'|'update'|'revoke') {
    if (this.busy_ || !this.state_.space) {
      return;
    }
    this.busy_ = true;
    this.message_ = action === 'connect' ? 'Connecting…' : 'Updating access…';
    try {
      const message = await sendWithPromise<string>('personalChangeModelAccess',
          this.state_.space, host, action, action === 'revoke' ? '' : this.selectedSite_);
      await this.refresh_();
      this.message_ = message || (action === 'revoke' ? 'Access revoked.' :
          action === 'update' ? 'Access updated. The expiry date stays the same.' :
          'Connected for 7 days. Open a new chat in your assistant.');
    } catch {
      this.message_ = 'Could not update access. Reload Settings and try again.';
    } finally {
      this.busy_ = false;
    }
  }

  override render() {
    const description = this.selectedSite_ === TASK_TABS ?
        'The assistant can use this space’s sign-ins to open background tabs, read pages, fill fields and click controls.' :
        this.selectedSite_ ? 'The assistant can read the current page and click controls on the selected site.' :
                             'The assistant can read the active tab, including signed-in content. It cannot click or type.';
    return html`<settings-section page-title="Model access"
        class="cr-centered-card-container">
      <div class="cr-row first"><div class="cr-padded-text">
        ${this.state_.name ? `Connect an assistant to use web pages in ${this.state_.name} for seven days.` :
                              'Open these settings in a regular browser space.'}
      </div></div>
      <div class="cr-row">
        <div class="flex cr-padded-text">
          <label for="site" class="row-title">Page actions</label>
          <div id="siteDescription" class="secondary">${description}</div>
        </div>
        <select id="site" class="md-select" aria-describedby="siteDescription"
            ?disabled="${this.busy_}"
            .value="${this.selectedSite_}"
            @change="${(e: Event) => {
              this.selectedSite_ = (e.target as HTMLSelectElement).value;
              this.changed_ = true;
              this.message_ = '';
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
          <div class="flex cr-padded-text">
            <div class="row-title">${name}</div>
            <div class="secondary">${grant ?
                `${grant.name ?? 'Paired space'} · ${grant.actions === TASK_TABS ? 'Browse in assistant tabs' : grant.actions ? 'Clicks on ' + grant.actions : 'Read only'} · Until ${new Date(grant.expires * 1000).toLocaleString()}` :
                'Not connected'}</div>
          </div>
          ${grant?.here && grant.actions !== this.selectedSite_ ? html`
            <cr-button id="${host}-update" aria-label="${'Update access for ' + name}"
                ?disabled="${this.busy_}"
                @click="${() => this.change_(host, 'update')}">
              Update access
            </cr-button>` : ''}
          <cr-button id="${host}" aria-label="${(grant ? 'Revoke ' : 'Connect ') + name}"
              ?disabled="${this.busy_ || !this.state_.space}"
              @click="${() => this.change_(host, grant ? 'revoke' : 'connect')}">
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
