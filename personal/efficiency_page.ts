// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
import 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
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

// The browser's answer about the list a navigation would use right now, and
// about automatic updates of it. `automatic` is 'unavailable' when this build
// has nowhere to get updates, and the choice is then hidden.
interface SiteProtection {
  health: 'active'|'outdated'|'unavailable';
  collected?: number;
  automatic: 'unavailable'|'off'|'paused'|'on';
  host: string;
  tried: boolean;
  checked?: number;
  googleOrigin?: string;
  googleRequested?: boolean;
  googleRunning?: boolean;
  googleReady?: boolean;
  googleFailed?: boolean;
  googleProfile?: boolean;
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
      #automatic { padding-block: 12px; }
      #automatic p { margin: 2px 0 0; }
      #automaticToggle { margin-inline-start: auto; }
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
    const {health, collected, automatic} = this.protection_;
    const advice = {
      unavailable: 'Update Dandy to get a newer list.',
      off: 'Turn on automatic list updates or update Dandy.',
      paused: 'Update Dandy to get a newer list.',
      on: 'Dandy will keep trying to download a newer list.',
    }[automatic];
    if (health === 'unavailable') {
      return 'Unavailable. Dandy has no usable list, so sites open without ' +
          `this check. ${advice}`;
    }
    const date = new Date(collected ?? NaN);
    const source = Number.isNaN(date.getTime()) ?
        'The list’s collection date is unknown.' :
        `List collected ${this.day_(date)}.`;
    return health === 'active' ?
        `Active. ${source}` :
        `Outdated but still in use. ${source} ${advice}`;
  }

  private day_(date: Date): string {
    return date.toLocaleDateString(
        undefined, {year: 'numeric', month: 'long', day: 'numeric'});
  }

  private automaticStatus_({automatic, checked, tried}: SiteProtection): string {
    if (automatic === 'off') {
      return 'Off.';
    }
    if (automatic === 'paused') {
      return 'Paused because automatic app updates are off. Turn them on ' +
          'under Space options to resume.';
    }
    const date = new Date(checked ?? NaN);
    if (!Number.isNaN(date.getTime())) {
      return `On. Last checked ${this.day_(date)}.`;
    }
    return tried ? 'On. No check has succeeded yet. Dandy will keep trying.' :
                   'On. The first check happens within a few minutes.';
  }

  private onAutomaticChange_(e: CustomEvent<boolean>) {
    // The browser records the choice, then sends the resulting state.
    chrome.send('dandySetAutomaticSiteProtection', [e.detail]);
  }

  private renderAutomatic_() {
    const status = this.protection_;
    if (typeof status === 'string' || status.automatic === 'unavailable') {
      return '';
    }
    return html`<div class="cr-row hr">
      <div id="automatic" class="cr-padded-text">
        <div id="automaticLabel">Update the phishing list automatically</div>
        <p id="automaticDetails" class="cr-secondary-text">About once a day, Dandy downloads the same signed list for everyone from ${status.host}. That server can see your IP address and the time, but not the sites you open. If you turn this off, a downloaded list stays in use until it expires.</p>
        <p id="automaticStatus" class="cr-secondary-text" role="status">${this.automaticStatus_(status)}</p>
      </div>
      <cr-toggle id="automaticToggle" aria-labelledby="automaticLabel"
          aria-describedby="automaticDetails automaticStatus"
          .checked="${status.automatic !== 'off'}"
          @change="${this.onAutomaticChange_}">
      </cr-toggle>
    </div>`;
  }

  private googleStatus_(state: SiteProtection): string {
    if (!state.googleRequested) {
      return 'Off. Local phishing checks are independent.';
    }
    if (!state.googleProfile) {
      return 'Safe Browsing is off in this profile. Check your security settings.';
    }
    if (!state.googleRunning) {
      return 'Restart Dandy to start Google checks.';
    }
    if (state.googleFailed) {
      return 'A Google check failed. Protection may be incomplete. Dandy will retry.';
    }
    if (!state.googleReady) {
      return 'Waiting for Google lists. Pages can open without Google checks.';
    }
    return 'Lists loaded. Confirming a possible match requires an internet connection.';
  }

  private renderGoogleChecks_() {
    const state = this.protection_;
    if (typeof state === 'string' || !state.googleOrigin) {
      return '';
    }
    return html`<div class="cr-row hr">
      <div class="cr-padded-text">
        <div id="googleLabel">Google Safe Browsing site checks</div>
        <p id="googleDetails" class="cr-secondary-text">
          Checks sites for phishing, malware and unwanted software across profiles,
          including Incognito. For possible matches, ${state.googleOrigin} forwards
          short hash prefixes to Google. The relay sees your IP address.
          A prefix can sometimes identify a site. These checks do not scan files.
          Restart to turn on. Turning off stops new requests immediately.
        </p>
        <p id="googleNotice" class="cr-secondary-text">
          Google can miss threats or flag safe sites by mistake.
          <a href="https://developers.google.com/safe-browsing/v4/advisory"
              target="_blank" rel="noreferrer">Advisory provided by Google</a>
        </p>
        <p id="googleStatus" role="status" class="cr-secondary-text">
          ${this.googleStatus_(state)} <a href="/security">Security settings</a>
        </p>
      </div>
      <cr-toggle id="googleToggle" aria-labelledby="googleLabel"
          aria-describedby="googleDetails googleNotice googleStatus"
          .checked="${!!state.googleRequested}"
          @change="${(e: CustomEvent<boolean>) => chrome.send('dandySetGoogleChecks', [e.detail])}">
      </cr-toggle>
    </div>`;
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
          <p>Dandy compares the site you open with a list of reported phishing sites stored on this device. It does not send the address anywhere, even when list updates are on. New or unlisted sites can still be dangerous. Dandy does not check downloads for malware.</p>
        </details>
      </div></div>
      ${this.renderAutomatic_()}
      ${this.renderGoogleChecks_()}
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
