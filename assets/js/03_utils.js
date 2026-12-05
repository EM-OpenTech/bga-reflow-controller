/*
 * SPDX-FileCopyrightText: 2026 EM-OpenTech
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * @file 03_utils.js
 * @brief Layer 1 Foundation: Mathematical formatting (DIN 1333), time formatting, DOM setters.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

const Format = {
    round: (val, decimals = 1, fallback = '--') => {
        if (val === null || val === undefined || val === '') {
            return fallback;
        }
        const num = Number(val);
        if (!Number.isFinite(num)) {
            return fallback;
        }
        const factor = Math.pow(10, decimals);
        return (Math.round((num + Number.EPSILON) * factor) / factor).toFixed(decimals);
    },
    temp: val => Format.round(val, 1, '0.0'),
    ramp: val => Format.round(val, 2, '0.00'),
    kp: val => Format.round(val, 2, '0.00'),
    kd: val => Format.round(val, 2, '0.00'),
    ki: val => Format.round(val, 3, '0.000'),
    alpha: val => Format.round(val, 3, '0.000'),
    int: val => {
        if (val === null || val === undefined || val === '') return '0';
        const num = Number(val);
        return Number.isFinite(num) ? Math.round(num).toString() : '0';
    },
    pct: val => {
        if (val === null || val === undefined || val === '') return '0';
        const num = Number(val);
        return Number.isFinite(num) ? Math.round(num).toString() : '0';
    },
    parseFloat: (val, fallback = 0) => {
        if (val === null || val === undefined || val === '') return fallback;
        const clean = String(val).replace(',', '.').trim();
        const num = Number.parseFloat(clean);
        return Number.isFinite(num) ? num : fallback;
    },
    parseInt: (val, fallback = 0) => {
        if (val === null || val === undefined || val === '') return fallback;
        const clean = String(val).replace(',', '.').trim();
        const num = Number.parseInt(clean, 10);
        return Number.isFinite(num) ? num : fallback;
    },
    profileName: val => {
        if (!val || typeof val !== 'string') return '';
        return val.replace(/\.json$/i, '');
    },
};

const ICONS = {
    TRASH: '<svg viewBox="0 0 24 24" class="icon-trash" width="14" height="14" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3 6h18M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6m3 0V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2M10 11v6M14 11v6"/></svg>',
};

function setText(id, text) {
    const el = $(id);
    if (el) el.innerText = text;
}

function formatTime(seconds) {
    const s = Math.max(0, Math.floor(seconds));
    const m = Math.floor(s / 60);
    const remS = s % 60;
    return `${m.toString().padStart(2, '0')}:${remS.toString().padStart(2, '0')}`;
}

const ReflowState = Object.freeze({
    IDLE: 0,
    PREHEAT: 1,
    SOAK: 2,
    REFLOW: 3,
    COOLING: 4,
    DONE: 5,
    FAULT: 6,
    AUTOTUNE: 7,
    BACKUP: 8,
});

function isConnectionLive() {
    return Boolean(
        store.wsConnected &&
        store.lastTelemetryTime > 0 &&
        ((Date.now() - store.lastTelemetryTime) < 5000)
    );
}

function isHeatingProcess(state = store.stateEnum) {
    return (
        state === ReflowState.PREHEAT ||
        state === ReflowState.SOAK ||
        state === ReflowState.REFLOW ||
        state === ReflowState.COOLING ||
        state === ReflowState.AUTOTUNE
    );
}

function isModificationBlocked(state = store.stateEnum) {
    if (!isConnectionLive()) {
        return true;
    }
    return isHeatingProcess(state) || state === ReflowState.DONE || state === ReflowState.BACKUP;
}

function isChartProfileBlocked(state = store.stateEnum) {
    if (!isConnectionLive()) {
        return true;
    }
    return state !== ReflowState.IDLE;
}

function canStartPreheat(state = store.stateEnum) {
    return state === ReflowState.IDLE;
}

function canStartReflow(state = store.stateEnum, preheatDone = store.preheatDone) {
    return state === ReflowState.IDLE || (state === ReflowState.PREHEAT && Boolean(preheatDone));
}

function canStartAutotune(state = store.stateEnum) {
    return state === ReflowState.IDLE;
}

function canSkipStep(state = store.stateEnum, preheatDone = store.preheatDone) {
    if (state === ReflowState.PREHEAT) {
        return !Boolean(preheatDone);
    }
    return (
        state === ReflowState.SOAK ||
        state === ReflowState.REFLOW ||
        state === ReflowState.COOLING
    );
}

function canAccessBackup(state = store.stateEnum) {
    return state === ReflowState.IDLE || state === ReflowState.BACKUP;
}

function isInBackupMode(state = store.stateEnum) {
    return state === ReflowState.BACKUP;
}

function isFaultState(state = store.stateEnum) {
    return state === ReflowState.FAULT;
}

function isChartRecording(state = store.stateEnum) {
    return (
        (state >= ReflowState.PREHEAT && state <= ReflowState.DONE) ||
        state === ReflowState.AUTOTUNE
    );
}

// ── Web Audio Synthesizer (Software Buzzer) ─────────────────────────────────
let _audioCtx = null;

function getAudioContext() {
    if (!_audioCtx && typeof window !== 'undefined') {
        const AudioCtxClass = window.AudioContext || window.webkitAudioContext;
        if (AudioCtxClass) {
            _audioCtx = new AudioCtxClass();
        }
    }
    if (_audioCtx && _audioCtx.state === 'suspended') {
        _audioCtx.resume().catch(() => {});
    }
    return _audioCtx;
}

if (typeof document !== 'undefined') {
    const unlockAudio = () => {
        if (_audioCtx && _audioCtx.state === 'suspended') {
            _audioCtx.resume().catch(() => {});
        }
    };
    document.addEventListener('pointerdown', unlockAudio, { passive: true });
    document.addEventListener('keydown', unlockAudio, { passive: true });
}

function playChime(ctx, notes, waveType = 'triangle', baseVol = 0.80) {
    let start = ctx.currentTime + 0.02;
    notes.forEach((n) => {
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.type = waveType;
        osc.frequency.setValueAtTime(n.freq, start);

        // Soft Attack (8ms) to eliminate harsh clicks
        gain.gain.setValueAtTime(0.0001, start);
        gain.gain.linearRampToValueAtTime(baseVol * (n.gain || 1.0), start + 0.008);

        // Exponential natural resonance decay
        gain.gain.exponentialRampToValueAtTime(0.0001, start + n.ringSec);

        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start(start);
        osc.stop(start + n.ringSec);

        start += n.offsetSec;
    });
}

const Sound = {
    playTone: (freq, durationMs, type = 'triangle', gainVal = 0.80) => {
        if (!store.softwareBuzzerEnabled) return;
        const ctx = getAudioContext();
        if (!ctx) return;
        try {
            const osc = ctx.createOscillator();
            const gainNode = ctx.createGain();
            const durSec = durationMs / 1000;
            osc.type = type;
            osc.frequency.setValueAtTime(freq, ctx.currentTime);
            gainNode.gain.setValueAtTime(0.0001, ctx.currentTime);
            gainNode.gain.linearRampToValueAtTime(gainVal, ctx.currentTime + 0.006);
            gainNode.gain.exponentialRampToValueAtTime(0.0001, ctx.currentTime + durSec);
            osc.connect(gainNode);
            gainNode.connect(ctx.destination);
            osc.start();
            osc.stop(ctx.currentTime + durSec);
        } catch (_) {}
    },
    playDoneMelody: () => {
        if (!store.softwareBuzzerEnabled) return;
        const ctx = getAudioContext();
        if (!ctx) return;
        try {
            // High-End Labor Chime (D5 -> A5 -> D6, Keysight/Agilent Vibe)
            playChime(ctx, [
                { freq: 587.33, offsetSec: 0.09, ringSec: 0.60, gain: 0.8 }, // D5
                { freq: 880.00, offsetSec: 0.10, ringSec: 0.70, gain: 0.9 }, // A5
                { freq: 1174.66, offsetSec: 0.00, ringSec: 0.85, gain: 1.0 }, // D6
            ], 'triangle', 0.80);
        } catch (_) {}
    },
    playPreheatDone: () => {
        if (!store.softwareBuzzerEnabled) return;
        const ctx = getAudioContext();
        if (!ctx) return;
        try {
            // Dual-Bell (F5 -> C6 Quinte, AirDrop-Style, harmonic overlap)
            playChime(ctx, [
                { freq: 698.46, offsetSec: 0.12, ringSec: 0.65, gain: 0.9 }, // F5
                { freq: 1046.50, offsetSec: 0.00, ringSec: 0.80, gain: 1.0 }, // C6
            ], 'triangle', 0.80);
        } catch (_) {}
    },
    playTimeoutAlert: () => {
        if (!store.softwareBuzzerEnabled) return;
        const ctx = getAudioContext();
        if (!ctx) return;
        try {
            // Urgent 3-tone descending alert (G5 -> Eb5 -> C5, soft attack warning)
            playChime(ctx, [
                { freq: 783.99, offsetSec: 0.14, ringSec: 0.30, gain: 0.9 }, // G5
                { freq: 622.25, offsetSec: 0.14, ringSec: 0.30, gain: 0.9 }, // Eb5
                { freq: 523.25, offsetSec: 0.00, ringSec: 0.60, gain: 1.0 }, // C5
            ], 'triangle', 0.85);
        } catch (_) {}
    },
};

// ── Scrollable Custom Select Wrapper (max 8 visible items) ──────────────────
const _scrollSelectClosers = [];

function enhanceScrollableSelect(selectOrId, opts = {}) {
    if (typeof document === 'undefined') return;
    const selectEl = typeof selectOrId === 'string' ? document.getElementById(selectOrId) : selectOrId;
    if (!selectEl || selectEl.dataset.scrollEnhanced === '1') return;
    selectEl.dataset.scrollEnhanced = '1';
    const selectId = selectEl.id || '';
    const searchable = opts.searchable !== false;

    const wrapper = document.createElement('div');
    wrapper.className = 'scroll-select';

    const trigger = document.createElement('button');
    trigger.type = 'button';
    if (selectId) {
        trigger.id = `${selectId}-trigger`;
    }
    trigger.className = 'scroll-select-trigger';
    trigger.setAttribute('aria-haspopup', 'listbox');
    trigger.setAttribute('aria-expanded', 'false');

    if (selectId) {
        const labelEl = document.querySelector(`label[for="${selectId}"]`);
        if (labelEl) {
            labelEl.setAttribute('for', trigger.id);
        }
    }

    const triggerText = document.createElement('span');
    triggerText.className = 'scroll-select-trigger-text';
    trigger.appendChild(triggerText);

    const menu = document.createElement('div');
    menu.className = 'scroll-select-menu';
    menu.setAttribute('role', 'listbox');

    const searchWrap = document.createElement('div');
    searchWrap.className = 'scroll-select-search-wrap';
    searchWrap.hidden = !searchable;
    const searchInput = document.createElement('input');
    searchInput.type = 'search';
    searchInput.className = 'scroll-select-search';
    searchInput.autocomplete = 'off';
    searchInput.placeholder = t('profile.search_placeholder', 'Search...');
    searchWrap.appendChild(searchInput);

    const listWrap = document.createElement('div');
    listWrap.className = 'scroll-select-list';

    const emptyMsg = document.createElement('div');
    emptyMsg.className = 'scroll-select-empty';
    emptyMsg.textContent = t('profile.search_empty', 'No matches');
    emptyMsg.hidden = true;

    menu.appendChild(searchWrap);
    menu.appendChild(listWrap);
    menu.appendChild(emptyMsg);

    selectEl.parentNode.insertBefore(wrapper, selectEl);
    wrapper.appendChild(selectEl);
    wrapper.appendChild(trigger);
    wrapper.appendChild(menu);
    selectEl.classList.add('scroll-select-native');
    selectEl.setAttribute('aria-hidden', 'true');
    selectEl.tabIndex = -1;

    const closeMenu = () => {
        wrapper.classList.remove('open');
        trigger.setAttribute('aria-expanded', 'false');
    };
    _scrollSelectClosers.push(closeMenu);

    const getVisibleOptions = () =>
        Array.from(listWrap.querySelectorAll('.scroll-select-option:not([hidden]):not(:disabled)'));

    const setHighlighted = targetBtn => {
        listWrap.querySelectorAll('.scroll-select-option.highlighted').forEach(btn => {
            btn.classList.remove('highlighted');
        });
        if (targetBtn) {
            targetBtn.classList.add('highlighted');
            if (typeof targetBtn.scrollIntoView === 'function') {
                targetBtn.scrollIntoView({ block: 'nearest' });
            }
        }
    };

    const filterOptions = () => {
        const q = searchInput.value.trim().toLowerCase();
        let visibleCount = 0;
        const buttons = listWrap.querySelectorAll('.scroll-select-option');
        buttons.forEach(btn => {
            const matches = !q || btn.textContent.toLowerCase().includes(q);
            btn.hidden = !matches;
            if (matches) {
                visibleCount++;
            }
        });
        emptyMsg.hidden = visibleCount > 0 || buttons.length === 0;
        const visible = getVisibleOptions();
        const activeVisible = visible.find(btn => btn.classList.contains('active'));
        setHighlighted(q ? visible[0] || null : activeVisible || visible[0] || null);
    };

    const syncSelection = () => {
        const selectedOpt = selectEl.options[selectEl.selectedIndex];
        triggerText.textContent = selectedOpt ? selectedOpt.textContent : '';
        const currentVal = selectEl.value;
        const buttons = listWrap.querySelectorAll('.scroll-select-option');
        buttons.forEach(btn => {
            const isActive = btn.dataset.value === currentVal;
            btn.classList.toggle('active', isActive);
            btn.setAttribute('aria-selected', isActive ? 'true' : 'false');
        });
    };

    const syncDisabled = () => {
        trigger.disabled = Boolean(selectEl.disabled);
        if (trigger.disabled) {
            closeMenu();
        }
    };

    const rebuildMenu = () => {
        listWrap.innerHTML = '';
        searchInput.placeholder = t('profile.search_placeholder', 'Search...');
        emptyMsg.textContent = t('profile.search_empty', 'No matches');
        Array.from(selectEl.options).forEach(opt => {
            if (opt.hidden) return;
            const item = document.createElement('button');
            item.type = 'button';
            item.className = 'scroll-select-option';
            item.setAttribute('role', 'option');
            item.dataset.value = opt.value;
            item.textContent = opt.textContent;
            item.disabled = Boolean(opt.disabled);
            item.addEventListener('click', () => {
                if (selectEl.disabled || opt.disabled) return;
                const changed = selectEl.value !== opt.value;
                selectEl.value = opt.value;
                closeMenu();
                if (changed) {
                    selectEl.dispatchEvent(new Event('change', { bubbles: true }));
                }
            });
            listWrap.appendChild(item);
        });
        filterOptions();
        syncSelection();
        syncDisabled();
    };

    const valueDesc = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'value');
    if (valueDesc && valueDesc.get && valueDesc.set) {
        Object.defineProperty(selectEl, 'value', {
            configurable: true,
            get() {
                return valueDesc.get.call(this);
            },
            set(val) {
                valueDesc.set.call(this, val);
                syncSelection();
            },
        });
    }

    const disabledDesc = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'disabled');
    if (disabledDesc && disabledDesc.get && disabledDesc.set) {
        Object.defineProperty(selectEl, 'disabled', {
            configurable: true,
            get() {
                return disabledDesc.get.call(this);
            },
            set(val) {
                disabledDesc.set.call(this, val);
                syncDisabled();
            },
        });
    }

    const moveHighlight = delta => {
        const visible = getVisibleOptions();
        if (visible.length === 0) return;
        const curIdx = visible.findIndex(btn => btn.classList.contains('highlighted'));
        const nextIdx =
            curIdx === -1
                ? delta > 0
                    ? 0
                    : visible.length - 1
                : (curIdx + delta + visible.length) % visible.length;
        setHighlighted(visible[nextIdx]);
    };

    searchInput.addEventListener('click', evt => evt.stopPropagation());
    searchInput.addEventListener('input', filterOptions);
    searchInput.addEventListener('keydown', evt => {
        if (evt.key === 'ArrowDown') {
            evt.preventDefault();
            moveHighlight(1);
        } else if (evt.key === 'ArrowUp') {
            evt.preventDefault();
            moveHighlight(-1);
        } else if (evt.key === 'Enter') {
            evt.preventDefault();
            const target =
                listWrap.querySelector('.scroll-select-option.highlighted:not([hidden]):not(:disabled)') ||
                getVisibleOptions()[0];
            if (target) {
                target.click();
            }
        }
    });

    trigger.addEventListener('keydown', evt => {
        if (evt.key === 'ArrowDown' || evt.key === 'ArrowUp') {
            evt.preventDefault();
            if (!wrapper.classList.contains('open')) {
                trigger.click();
            } else {
                moveHighlight(evt.key === 'ArrowDown' ? 1 : -1);
            }
        } else if (evt.key === 'Enter' && wrapper.classList.contains('open')) {
            evt.preventDefault();
            const target =
                listWrap.querySelector('.scroll-select-option.highlighted:not([hidden]):not(:disabled)') ||
                getVisibleOptions()[0];
            if (target) {
                target.click();
            }
        }
    });

    trigger.addEventListener('click', evt => {
        evt.stopPropagation();
        if (trigger.disabled) return;
        const willOpen = !wrapper.classList.contains('open');
        _scrollSelectClosers.forEach(fn => fn());
        if (willOpen) {
            searchInput.value = '';
            filterOptions();
            wrapper.classList.add('open');
            trigger.setAttribute('aria-expanded', 'true');
            const activeItem = listWrap.querySelector('.scroll-select-option.active');
            if (activeItem && typeof activeItem.scrollIntoView === 'function') {
                activeItem.scrollIntoView({ block: 'nearest' });
            }
            if (searchable) {
                searchInput.focus();
            }
        }
    });

    selectEl.addEventListener('change', syncSelection);

    const observer = new MutationObserver(rebuildMenu);
    observer.observe(selectEl, {
        childList: true,
        subtree: true,
        characterData: true,
        attributes: true,
        attributeFilter: ['disabled'],
    });

    rebuildMenu();
}

if (typeof document !== 'undefined') {
    document.addEventListener('click', evt => {
        if (!evt.target.closest('.scroll-select')) {
            _scrollSelectClosers.forEach(fn => fn());
        }
    });
    document.addEventListener('keydown', evt => {
        if (evt.key === 'Escape') {
            _scrollSelectClosers.forEach(fn => fn());
        }
    });
}
