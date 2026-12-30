// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import './settings_page/settings_section.js';

import {CrLitElement, css, html, type PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';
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
  management?: 'off'|'read'|'manage';
  changes?: Array<{key: string, previous: string, value: string, at: number, change_id: string}>;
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
      .guide { padding: 14px var(--cr-section-padding); overflow-wrap: anywhere; }
      .guide p { margin: 4px 0 0; line-height: 1.55; }
      .step { font-size: 1.08em; font-weight: 500; margin: 0; padding: 0; color: var(--cr-primary-text-color); }
      .step span { color: var(--cr-link-color); margin-inline-end: 8px; }
      .example {
        background: var(--cr-hover-background-color);
        border-radius: 10px;
        margin: 12px 0;
        padding: 12px 16px;
        line-height: 1.55;
        user-select: text;
      }
      .guide summary { cursor: pointer; color: var(--cr-link-color); }
      .guide details { margin-top: 16px; }
      .setting-choice { display: flex; align-items: center; gap: 8px 20px; flex-wrap: wrap; }
      .setting-choice > div { flex: 1 1 230px; }
      .setting-choice select { margin-inline-start: 0; }
      .guide.settings { padding-block-start: 0; }
      .actions { display: flex; flex-wrap: wrap; gap: 8px; }
      .row-title { font-size: 1.08em; font-weight: 500; }
      #site { max-inline-size: min(50%, 28em); font-size: inherit; }
      @media (max-width: 560px) {
        .cr-row { flex-wrap: wrap; }
        .actions { width: 100%; }
        .flex.cr-padded-text { flex-basis: 100%; padding-inline-end: 0; }
        #site { max-inline-size: 100%; }
        #site, cr-button { margin-block-end: 12px; }
      }
      select, cr-button { min-inline-size: 0; max-inline-size: 100%; }
      #site { text-overflow: ellipsis; }
      .cr-row[hidden] { display: none; }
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

  private async change_(host: Host, action: 'connect'|'update'|'revoke'|'manage'|'undo', value = '') {
    if (this.busy_ || !this.state_.space) {
      return;
    }
    this.busy_ = true;
    this.message_ = action === 'connect' ? 'Connecting…' : 'Updating access…';
    try {
      const message = await sendWithPromise<string>('personalChangeModelAccess',
          this.state_.space, host, action, action === 'connect' || action === 'update' ? this.selectedSite_ : value);
      await this.refresh_();
      this.message_ = message || (action === 'revoke' ? 'Access revoked.' :
          action === 'manage' ? 'Settings access updated.' :
          action === 'undo' ? 'Change undone.' :
          action === 'update' ? 'Access updated. The expiry date stays the same.' :
          'Connected for 7 days. Open a new chat in your assistant.');
    } catch {
      this.message_ = 'Could not update access. Reload Settings and try again.';
    } finally {
      this.busy_ = false;
    }
  }

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    // Lit sets properties before it inserts dynamic site options. Apply the
    // selection afterwards, including when the list changes on window focus.
    const menu = this.shadowRoot.querySelector<HTMLSelectElement>('#site');
    if (menu && menu.value !== this.selectedSite_) {
      menu.value = this.selectedSite_;
    }
  }

  private async copyExample_(prompt: string) {
    try {
      await navigator.clipboard.writeText(prompt);
      this.message_ = 'Prompt copied. Paste it into a new assistant chat.';
    } catch {
      this.message_ = 'Select the example text and press ⌘C to copy it.';
    }
  }

  override render() {
    const browse = this.selectedSite_ === TASK_TABS;
    const example = browse ?
        'Use Dandy to open https://docs.python.org/3/tutorial/ in the background. Which chapter covers exceptions? Give me its title and link.' :
        'Use Dandy to read my current tab. Give me the main heading and a two-sentence summary.';
    const ready = Object.values(this.state_.clients ?? {}).some(
        c => c.here && c.actions === this.selectedSite_);
    const description = this.selectedSite_ === TASK_TABS ?
        'Read, click and fill fields in assistant tabs using this Space’s sign-ins, even while you work in another Space.' :
        this.selectedSite_ ? `Read the active tab. Allow clicks only on ${this.selectedSite_}.` :
                             'Read the active tab only. No clicks or typing.';
    return html`<settings-section page-title="Model access"
        class="cr-centered-card-container">
      <div class="guide first">
        <h2 class="step"><span>1</span>Choose what to share</h2>
        <p>Codex and Claude Code can ask Dandy for a specific link, table row or
          button without sending a screenshot of the whole page.</p>
        <p class="secondary">${this.state_.name ?
            `Access lasts seven days in ${this.state_.name}. Your assistant receives the page data it requests, including signed-in content.` :
            'Open these settings in a regular browser Space.'}</p>
      </div>
      <div class="cr-row">
        <div class="flex cr-padded-text">
          <label for="site" class="row-title">Page actions</label>
          <div id="siteDescription" class="secondary">${description}</div>
        </div>
        <select id="site" class="md-select" title=${this.selectedSite_ && !browse ? this.selectedSite_ : ''} aria-describedby="siteDescription"
            ?disabled="${this.busy_}"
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
      <div class="guide hr">
        <h2 class="step"><span>2</span>Connect your assistant</h2>
        <p class="secondary">Settings access is optional and separate from page access.</p>
        <details id="setupRequirements">
          <summary>Setup requirements for this Mac</summary>
          <p>Install Codex or Claude Code and Python 3.9 or newer.
            Dandy can also find Codex in the ChatGPT app.</p>
          <p>If Python is missing, <a href="https://www.python.org/downloads/macos/"
              target="_blank" rel="noopener noreferrer">get Python for macOS</a>,
            reopen Dandy and choose Connect again.</p>
        </details>
      </div>
      ${(['codex', 'claude'] as const).map(host => {
        const name = host === 'codex' ? 'Codex' : 'Claude Code';
        const grant = this.state_.clients?.[host];
        return html`<div class="cr-row">
          <div class="flex cr-padded-text">
            <div class="row-title">${name}</div>
            <div class="secondary">${grant ?
                `${grant.name ?? 'Paired space'} · ${grant.actions === TASK_TABS ? 'Browse in assistant tabs' : grant.actions ? 'Clicks on ' + grant.actions : 'Read current page'} · Until ${new Date(grant.expires * 1000).toLocaleString(undefined, {month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit'})}` :
                'Not connected'}</div>
          </div>
          <div class="actions">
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
          </div>
        </div>
        ${grant?.here ? html`
          <div class="guide settings">
            <div class="setting-choice">
              <div>
                <label for="${host}-settings">Settings access</label>
                <p class="secondary" id="${host}-scope">${grant.management === 'manage' ?
                    'Can change Space appearance, tab names and PR layout. Privacy stays manual.' :
                    grant.management === 'read' ?
                    'Can read Space preferences and search suggestion status.' :
                    'Can search the guide without reading your settings.'}</p>
              </div>
              <select id="${host}-settings" class="md-select" ?disabled="${this.busy_}"
                  aria-label="${name} settings access" aria-describedby="${host}-scope"
                  @change="${(e: Event) => this.change_(host, 'manage', (e.target as HTMLSelectElement).value)}">
                <option value="off" .selected="${!grant.management || grant.management === 'off'}">Help only</option>
                <option value="read" .selected="${grant.management === 'read'}">Read settings</option>
                <option value="manage" .selected="${grant.management === 'manage'}">Manage this Space</option>
              </select>
            </div>
            ${grant.changes?.length ? html`
              <details>
                <summary>Recent changes (${grant.changes.length})</summary>
                ${[...grant.changes].reverse().map((item, index) => html`
                  <div class="cr-row">
                    <div class="flex">${item.key.replaceAll('_', ' ')} · ${item.previous} → ${item.value}
                      <div class="secondary">${new Date(item.at * 1000).toLocaleString()}</div>
                    </div>
                    ${index === 0 ? html`<cr-button ?disabled="${this.busy_}"
                      @click="${() => this.change_(host, 'undo', item.change_id)}">Undo</cr-button>` : ''}
                  </div>`)}
              </details>` : ''}
          </div>` : ''}`;
      })}
      <div role="status" aria-live="polite" class="cr-row" ?hidden="${!this.message_}">
        <div class="cr-padded-text">${this.message_}</div>
      </div>
      <div class="guide hr">
        <h2 class="step"><span>3</span>Try a new chat</h2>
        <p class="secondary">${ready ? '' : 'Connect or update access first. '}
          ${browse ?
              'Paste the prompt into your assistant. You can switch Spaces while it works.' :
              'Open a web page in this Space, then paste the prompt into your assistant.'}</p>
        <div class="example" id="example">${example}</div>
        <cr-button id="copy-example" ?disabled=${this.busy_} @click=${() => this.copyExample_(example)}>
          Copy prompt
        </cr-button>
        <p class="secondary">Try “How do I find a tab in Dandy?” With Manage enabled,
          try “Make this Space sky blue.”</p>
        <details>
          <summary>Connection help and privacy</summary>
          <p>Read shares the Space color, icon, smart naming, PR sorting and grouping, search
            suggestion status and your assistant’s latest edit. Manage adds Space edits and
            background Settings shortcuts. You can undo the latest edit under Recent changes.</p>
          <p>Reconnect older installations and start a new chat to get the latest tools.</p>
          <p>Dandy sets up a local MCP server. If the tools are missing,
            restart the assistant and open a new chat.</p>
          <p>Sign in directly on websites. Your assistant may ask for approval.
            Use Revoke above to stop access early. Revoking access cannot recall
            data already sent to your assistant.</p>
        </details>
      </div>
    </settings-section>`;
  }

  async searchContents(query: string) {
    const result = await getSearchManager().search(query, this);
    return result.getSearchResult();
  }
}
customElements.define('personal-model-access-page', ModelAccessPage);
