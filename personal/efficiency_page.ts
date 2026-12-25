// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
import './controls/settings_toggle_button.js';
import './settings_page/settings_section.js';

import {CrLitElement, css, html} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {NetworkPredictionOptions} from './performance_page/constants.js';
import {MemorySaverModeState} from './performance_page/performance_metrics_proxy.js';
import {getSearchManager} from './search_settings.js';
import type {SettingsPlugin} from './settings_main/settings_plugin.js';
import {getCss as sharedStyle} from './settings_shared_lit.css.js';
import {CookieControlsMode} from './site_settings/constants.js';

// Bind the same controls, policy indicators and preferences as the detailed
// pages. Opening this view must never write or normalize a preference.
class EfficiencyPage extends CrLitElement implements SettingsPlugin {
  static override get styles() {
    return [sharedStyle(), css`
      settings-section.cr-centered-card-container { min-width: 0; }
      h2 { font-size: inherit; font-weight: 500; margin: 0; }
    `];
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
