// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
import './controls/settings_toggle_button.js';
import './settings_page/settings_section.js';

import {addWebUiListener, removeWebUiListener, sendWithPromise, type WebUiListener} from 'chrome://resources/js/cr.js';
import {CrLitElement, css, html} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {NetworkPredictionOptions} from './performance_page/constants.js';
import {MemorySaverModeState} from './performance_page/performance_metrics_proxy.js';
import {getSearchManager} from './search_settings.js';
import type {SettingsPlugin} from './settings_main/settings_plugin.js';
import {getCss as sharedStyle} from './settings_shared_lit.css.js';
import {CookieControlsMode} from './site_settings/constants.js';

// The browser's answer about the list a navigation would use right now.
interface SiteProtection {
  health: 'active'|'outdated'|'unavailable';
  collected?: number;
}

// Bind the same controls, policy indicators and preferences as the detailed
// pages. Opening this view must never write or normalize a preference.
class EfficiencyPage extends CrLitElement implements SettingsPlugin {
  static override get styles() {
    return [sharedStyle(), css`
      settings-section.cr-centered-card-container { min-width: 0; }
      h2 { font-size: inherit; font-weight: 500; margin: 0; }
      #protection { padding-block: 12px; }
      #protection p { margin: 2px 0 0; }
      #protection details { margin-top: 6px; }
      #protection summary { cursor: pointer; width: fit-content; }
    `];
  }

  static override get properties() {
    return {protection_: {type: Object}};
  }
  private accessor protection_: SiteProtection|'checking'|'failed' = 'checking';
  private protectionListener_: WebUiListener|null = null;
  // Rises with every answer or disconnect, so a slow reply cannot undo either.
  private protectionRevision_ = 0;

  override connectedCallback() {
    super.connectedCallback();
    // The browser sends each later change. It owns the clock and the list.
    this.protectionListener_ = addWebUiListener(
        'dandy-site-protection-changed', (status: SiteProtection) => {
          ++this.protectionRevision_;
          this.protection_ = status;
        });
    document.addEventListener('visibilitychange', this.watchProtection_);
    this.watchProtection_();
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    ++this.protectionRevision_;
    document.removeEventListener('visibilitychange', this.watchProtection_);
    if (this.protectionListener_) {
      removeWebUiListener(this.protectionListener_);
      this.protectionListener_ = null;
    }
    chrome.send('dandyUnwatchSiteProtection');
  }

  private watchProtection_ = async () => {
    if (document.visibilityState !== 'visible') {
      return;
    }
    const revision = ++this.protectionRevision_;
    let answer: SiteProtection|'failed';
    try {
      answer =
          await sendWithPromise<SiteProtection>('dandyWatchSiteProtection');
    } catch {
      answer = 'failed';
    }
    if (revision === this.protectionRevision_) {
      this.protection_ = answer;
    }
  };

  private protectionStatus_(): string {
    if (this.protection_ === 'checking') {
      return 'Checking the list';
    }
    if (this.protection_ === 'failed') {
      return 'Status could not be read. Reload this page to try again.';
    }
    const {health, collected} = this.protection_;
    if (health === 'unavailable') {
      return 'Unavailable. Dandy has no usable list, so sites open without ' +
          'this check. Update Dandy to get a newer list.';
    }
    const date = new Date(collected ?? NaN);
    const source = Number.isNaN(date.getTime()) ?
        'The list’s collection date is unknown.' :
        `List collected ${date.toLocaleDateString(undefined, {
          year: 'numeric',
          month: 'long',
          day: 'numeric',
        })}.`;
    return health === 'active' ?
        `Active. ${source}` :
        `Outdated but still in use. ${source} Update Dandy to get a newer list.`;
  }

  override render() {
    return html`<settings-section page-title="Privacy and resources"
        class="cr-centered-card-container">
      <h2 class="cr-row first">This profile</h2>
      <settings-toggle-button id="cookies"
          pref-key="profile.cookie_controls_mode"
          label="Block third-party cookies"
          sub-label="Limit cross-site tracking. Some sign-ins and embedded content may need a site exception."
          .numericCheckedValue="${CookieControlsMode.BLOCK_THIRD_PARTY}"
          .numericUncheckedValues="${[CookieControlsMode.INCOGNITO_ONLY, CookieControlsMode.OFF]}">
      </settings-toggle-button>
      <settings-toggle-button id="suggestions" class="hr"
          pref-key="search.suggest_enabled"
          label="Suggest searches as you type"
          sub-label="Send typed text to your search engine for suggestions. Local history and bookmark matches still work when off.">
      </settings-toggle-button>
      <settings-toggle-button id="preload" class="hr"
          pref-key="net.network_prediction_options"
          label="Preload pages"
          sub-label="Load likely destinations before you visit them. Turn off to reduce speculative requests and data use."
          .numericCheckedValue="${NetworkPredictionOptions.STANDARD}"
          .numericUncheckedValues="${[NetworkPredictionOptions.DISABLED]}">
      </settings-toggle-button>
      <h2 class="cr-row hr">All profiles on this device</h2>
      <settings-toggle-button id="memory"
          pref-key="performance_tuning.high_efficiency_mode.state"
          label="Memory Saver"
          sub-label="Free memory from inactive tabs. A tab may reload when you return to it."
          .numericCheckedValue="${MemorySaverModeState.ENABLED}"
          .numericUncheckedValues="${[MemorySaverModeState.DISABLED]}">
      </settings-toggle-button>
      <div class="cr-row hr"><div id="protection" class="cr-padded-text">
        <div>Local phishing checks</div>
        <p id="protectionStatus" class="cr-secondary-text">${this.protectionStatus_()}</p>
        <details class="cr-secondary-text">
          <summary>What this checks</summary>
          <p>Dandy compares the site you open with a list of reported phishing sites stored on this device. It does not send the address anywhere. New or unlisted sites can still be dangerous. Dandy does not check downloads for malware.</p>
        </details>
      </div></div>
      <div class="cr-row hr"><div class="cr-padded-text">
        <a href="/cookies">Cookie exceptions</a> ·
        <a href="/performance">Performance settings</a>
      </div></div>
    </settings-section>`;
  }

  async searchContents(query: string) {
    const result = await getSearchManager().search(query, this);
    return result.getSearchResult();
  }
}
customElements.define('dandy-efficiency-page', EfficiencyPage);
