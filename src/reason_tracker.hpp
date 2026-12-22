#pragma once

#include "config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace ccp {

// GTA VI 1.0.2.1 Criminal Profile (Temperament) tier naming from verified IS_HIGH/MEDIUM/LOW:
//   condition == 3 -> Irredeemable (locked)
//   level >= 7     -> Professional (High)
//   level 4..6     -> Hardened (Medium)
//   level 2..3     -> Violent (Low)
//   level <= 1     -> Psycho (Extreme Low)
enum class ProfileTier {
    Unknown = 0,
    Professional,
    Hardened,
    Violent,
    Psycho,
    Irredeemable
};

inline ProfileTier tier_from_level_cond(int32_t level, int32_t cond) {
    if (cond == 3) return ProfileTier::Irredeemable;
    if (level >= 7) return ProfileTier::Professional;
    if (level >= 4) return ProfileTier::Hardened;
    if (level >= 2) return ProfileTier::Violent;
    if (level >= 0) return ProfileTier::Psycho;
    return ProfileTier::Unknown;
}

inline const char* tier_name(ProfileTier t) {
    switch (t) {
    case ProfileTier::Professional: return "Professional";
    case ProfileTier::Hardened:     return "Hardened";
    case ProfileTier::Violent:      return "Violent";
    case ProfileTier::Psycho:       return "Psycho";
    case ProfileTier::Irredeemable: return "Irredeemable";
    default:                        return "Criminal Profile";
    }
}

inline Rgb tier_accent_rgb(ProfileTier t, const ResolvedStyle& st) {
    switch (t) {
    case ProfileTier::Professional: return st.professional_face_rgb();
    case ProfileTier::Hardened:     return st.hardened_face_rgb();
    case ProfileTier::Violent:      return {239, 68, 68};   // #EF4444
    case ProfileTier::Psycho:       return {185, 28, 28};   // #B91C1C
    case ProfileTier::Irredeemable: return {148, 163, 184}; // #94A3B8
    default:                        return {226, 232, 240};
    }
}

struct GameplayContext {
    int32_t player_id = -1;
    int32_t wanted_level = 0;
    float wanted_score = 0.0f;
    bool witnesses_active = false;
    bool law_aware = false;
    bool shooting = false;
    bool melee = false;
    bool in_vehicle = false;
    bool stolen_vehicle = false;
    float temp_value = 0.0f;
    int32_t temp_level = -1;
    int32_t temp_condition = 0;
    bool has_temp_sample = false;

    uint64_t last_wanted_up_ms = 0;
    uint64_t last_wanted_down_ms = 0;
    uint64_t last_witness_ms = 0;
    uint64_t last_law_aware_ms = 0;
    uint64_t last_shot_ms = 0;
    uint64_t last_melee_ms = 0;
    uint64_t last_stolen_ms = 0;
    uint64_t last_stealth_ms = 0;
};

struct ReasonEntry {
    uint64_t timestamp_ms = 0;
    uint32_t reason_hash = 0;
    float raw_delta = 0.0f;
    float actual_delta = 0.0f;
    float value_after = 0.0f;
    int32_t level_before = -1;
    int32_t level_after = -1;
    int32_t condition = 0;
    bool is_tier_shift = false;
    std::string label;
};

struct OverlaySnapshot {
    bool visible = false;
    float alpha = 0.0f; // 0..cfg.opacity
    ProfileTier tier = ProfileTier::Unknown;
    ProfileTier prev_tier = ProfileTier::Unknown;
    bool is_manual_check = false;
    bool has_tier_shift = false;
    std::string header;
    std::vector<std::string> lines;
    Rgb accent{56, 189, 248};
};

inline std::string fmt_hash_hex(uint32_t h) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", h);
    return buf;
}

inline std::string fmt_delta(float d) {
    char buf[24];
    if (std::fabs(d) < 0.05f) return "0";
    std::snprintf(buf, sizeof(buf), d > 0.0f ? "+%.1f" : "%.1f", d);
    return buf;
}

inline float smoothstep01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

inline float compute_fade_alpha(
    uint64_t now_ms,
    uint64_t trigger_ms,
    const ReasonOverlayConfig& cfg
) {
    if (!cfg.enabled || trigger_ms == 0 || now_ms < trigger_ms) return 0.0f;
    double elapsed = static_cast<double>(now_ms - trigger_ms) / 1000.0;
    double fi = std::max(0.0, cfg.fade_in_seconds);
    double hold = std::max(0.1, cfg.duration_seconds);
    double fo = std::max(0.1, cfg.fade_out_seconds);
    double total = fi + hold + fo;
    if (elapsed >= total) return 0.0f;

    float env = 1.0f;
    if (fi > 0.0 && elapsed < fi) {
        env = smoothstep01(static_cast<float>(elapsed / fi));
    } else if (elapsed > fi + hold) {
        env = 1.0f - smoothstep01(static_cast<float>((elapsed - fi - hold) / fo));
    }
    return env * static_cast<float>(std::clamp(cfg.opacity, 0.05, 1.0));
}

class ReasonTracker {
public:
    static constexpr size_t kMaxHistory = 24;
    static constexpr uint32_t kSkipUiReasonHash = 0x943FC5F5u; // verified at 0x145B679BD

    void update_context(uint64_t now_ms, const GameplayContext& sample, bool& out_temp_changed) {
        std::lock_guard<std::mutex> lk(mu_);
        out_temp_changed = false;

        if (sample.wanted_level > ctx_.wanted_level) ctx_.last_wanted_up_ms = now_ms;
        if (sample.wanted_level < ctx_.wanted_level) ctx_.last_wanted_down_ms = now_ms;

        if (sample.witnesses_active) ctx_.last_witness_ms = now_ms;
        if (sample.law_aware) ctx_.last_law_aware_ms = now_ms;
        if (sample.shooting) ctx_.last_shot_ms = now_ms;
        if (sample.melee) ctx_.last_melee_ms = now_ms;
        if (sample.stolen_vehicle) ctx_.last_stolen_ms = now_ms;

        if (sample.has_temp_sample && ctx_.has_temp_sample) {
            bool lvl_changed = (sample.temp_level != ctx_.temp_level && sample.temp_level >= 0);
            bool cond_changed = (sample.temp_condition != ctx_.temp_condition);
            if (lvl_changed || cond_changed) {
                out_temp_changed = true;
                if (now_ms - last_delta_ms_ > 1500) {
                    ReasonEntry e;
                    e.timestamp_ms = now_ms;
                    e.raw_delta = sample.temp_value - ctx_.temp_value;
                    e.actual_delta = e.raw_delta;
                    e.value_after = sample.temp_value;
                    e.level_before = ctx_.temp_level;
                    e.level_after = sample.temp_level;
                    e.condition = sample.temp_condition;
                    e.is_tier_shift = lvl_changed;
                    e.label = derive_label_locked(now_ms, 0u, e.actual_delta, e.condition, {});
                    push_entry_locked(std::move(e));
                    trigger_popup_locked(now_ms, false, ctx_.temp_level, sample.temp_level, sample.temp_condition);
                }
            }
        }

        ctx_.player_id = sample.player_id;
        ctx_.wanted_level = sample.wanted_level;
        ctx_.wanted_score = sample.wanted_score;
        ctx_.witnesses_active = sample.witnesses_active;
        ctx_.law_aware = sample.law_aware;
        ctx_.shooting = sample.shooting;
        ctx_.melee = sample.melee;
        ctx_.in_vehicle = sample.in_vehicle;
        ctx_.stolen_vehicle = sample.stolen_vehicle;
        if (sample.has_temp_sample) {
            ctx_.temp_value = sample.temp_value;
            ctx_.temp_level = sample.temp_level;
            ctx_.temp_condition = sample.temp_condition;
            ctx_.has_temp_sample = true;
        }
    }

    void mark_stealth_activity(uint64_t now_ms) {
        std::lock_guard<std::mutex> lk(mu_);
        ctx_.last_stealth_ms = now_ms;
    }

    // Called from TEMP_DELTA_CORE (0x02848910) detour — zero native calls!
    bool record_delta(
        uint64_t now_ms,
        uint32_t reason_hash,
        float raw_delta,
        float old_val,
        float new_val,
        int32_t condition,
        const ReasonOverlayConfig& cfg,
        std::string* out_debug_new_hash = nullptr
    ) {
        std::lock_guard<std::mutex> lk(mu_);
        last_delta_ms_ = now_ms;
        float eff_delta = (std::fabs(new_val - old_val) > 0.001f) ? (new_val - old_val) : raw_delta;
        if (reason_hash == kSkipUiReasonHash && std::fabs(eff_delta) < 0.001f) {
            return false;
        }

        ReasonEntry e;
        e.timestamp_ms = now_ms;
        e.reason_hash = reason_hash;
        e.raw_delta = raw_delta;
        e.actual_delta = eff_delta;
        e.value_after = new_val;
        e.level_before = ctx_.temp_level;
        e.level_after = ctx_.temp_level;
        e.condition = condition;
        e.is_tier_shift = false;
        e.label = derive_label_locked(now_ms, reason_hash, eff_delta, condition, cfg.reason_labels);

        if (out_debug_new_hash && reason_hash != 0 && seen_hashes_.insert(reason_hash).second) {
            *out_debug_new_hash = "seen temperament reason_hash=" + fmt_hash_hex(reason_hash) +
                                  " delta=" + fmt_delta(eff_delta) +
                                  " mapped=\"" + e.label + "\"";
        }

        // Coalesce identical consecutive reason bursts within 400ms (e.g. multi-hit loop)
        if (!history_.empty() &&
            history_.front().reason_hash == reason_hash &&
            history_.front().label == e.label &&
            now_ms - history_.front().timestamp_ms <= 400) {
            history_.front().timestamp_ms = now_ms;
            history_.front().raw_delta += raw_delta;
            history_.front().actual_delta += eff_delta;
            history_.front().value_after = new_val;
            return false;
        }

        push_entry_locked(std::move(e));
        return true;
    }

    // Called from TEMP_UI_TRIGGER (0x05B679B0) when the game pops the HUD icon!
    void on_ui_trigger(uint64_t now_ms, int32_t delta_int, uint32_t reason_hash, const ReasonOverlayConfig& cfg) {
        if (delta_int == 0 || reason_hash == kSkipUiReasonHash) return;
        std::lock_guard<std::mutex> lk(mu_);
        // If TEMP_DELTA_CORE didn't just log this trigger in the last 1s, add an entry so the list is never blank.
        if (history_.empty() || (history_.front().reason_hash != reason_hash && now_ms - history_.front().timestamp_ms > 1000)) {
            ReasonEntry e;
            e.timestamp_ms = now_ms;
            e.reason_hash = reason_hash;
            e.raw_delta = static_cast<float>(delta_int);
            e.actual_delta = static_cast<float>(delta_int);
            e.value_after = ctx_.temp_value;
            e.level_before = ctx_.temp_level;
            e.level_after = ctx_.temp_level;
            e.condition = ctx_.temp_condition;
            e.label = derive_label_locked(now_ms, reason_hash, e.actual_delta, e.condition, cfg.reason_labels);
            push_entry_locked(std::move(e));
        }
        trigger_popup_locked(now_ms, false, prev_level_seen_, ctx_.temp_level, ctx_.temp_condition);
    }

    // Called from TEMP_EVT_CTOR (0x05CC9FE0) for CEventStoryCharacterTemperamentChanged (0x22E)
    void on_temp_event(uint64_t now_ms, float delta, uint32_t reason_hash, const ReasonOverlayConfig& cfg) {
        if (reason_hash == kSkipUiReasonHash) return;
        std::lock_guard<std::mutex> lk(mu_);
        if (history_.empty() || (history_.front().reason_hash != reason_hash && now_ms - history_.front().timestamp_ms > 1000)) {
            ReasonEntry e;
            e.timestamp_ms = now_ms;
            e.reason_hash = reason_hash;
            e.raw_delta = delta;
            e.actual_delta = delta;
            e.value_after = ctx_.temp_value;
            e.level_before = ctx_.temp_level;
            e.level_after = ctx_.temp_level;
            e.condition = ctx_.temp_condition;
            e.label = derive_label_locked(now_ms, reason_hash, delta, e.condition, cfg.reason_labels);
            push_entry_locked(std::move(e));
        }
        trigger_popup_locked(now_ms, false, prev_level_seen_, ctx_.temp_level, ctx_.temp_condition);
    }

    // Called when player holds D-pad Right (or optional manual_check_vk) to inspect Criminal Profile
    void on_manual_check(uint64_t now_ms) {
        std::lock_guard<std::mutex> lk(mu_);
        trigger_popup_locked(now_ms, true, ctx_.temp_level, ctx_.temp_level, ctx_.temp_condition);
    }

    OverlaySnapshot build_snapshot(uint64_t now_ms, const ResolvedStyle& style) const {
        OverlaySnapshot snap;
        const auto& cfg = style.overlay;
        if (!cfg.enabled) return snap;

        std::lock_guard<std::mutex> lk(mu_);
        float a = compute_fade_alpha(now_ms, last_trigger_ms_, cfg);
        if (a <= 0.005f) return snap;

        snap.visible = true;
        snap.alpha = a;
        snap.is_manual_check = last_was_manual_;
        snap.tier = tier_from_level_cond(popup_level_after_, popup_cond_);
        snap.prev_tier = tier_from_level_cond(popup_level_before_, popup_cond_);
        snap.has_tier_shift = (!last_was_manual_ &&
                               snap.prev_tier != ProfileTier::Unknown &&
                               snap.tier != ProfileTier::Unknown &&
                               snap.prev_tier != snap.tier);
        snap.accent = tier_accent_rgb(snap.tier, style);

        if (cfg.show_tier_header) {
            if (snap.has_tier_shift) {
                snap.header = std::string(tier_name(snap.prev_tier)) + " \xE2\x86\x92 " + tier_name(snap.tier);
            } else {
                snap.header = std::string(tier_name(snap.tier)) + " \xC2\xB7 Recent factors";
            }
        }

        const size_t limit = static_cast<size_t>(std::clamp(cfg.max_lines, 1, 8));
        if (history_.empty()) {
            snap.lines.push_back("\xE2\x80\xA2 No shifts recorded yet this session");
            return snap;
        }

        // Prefer reasons within last 10 minutes on manual check, or last 45s on auto popup (falling back to most recent)
        const uint64_t max_age_ms = last_was_manual_ ? 600000ull : 45000ull;
        for (const auto& e : history_) {
            if (snap.lines.size() >= limit) break;
            if (!snap.lines.empty() && now_ms > e.timestamp_ms && (now_ms - e.timestamp_ms) > max_age_ms) {
                break;
            }
            std::string line = "\xE2\x80\xA2 " + e.label;
            if (cfg.show_delta_sign && std::fabs(e.actual_delta) >= 0.05f) {
                line += "  (" + fmt_delta(e.actual_delta) + ")";
            }
            if (cfg.show_raw_hash && e.reason_hash != 0) {
                line += "  [" + fmt_hash_hex(e.reason_hash) + "]";
            }
            if (cfg.show_age_seconds && now_ms >= e.timestamp_ms) {
                uint64_t secs = (now_ms - e.timestamp_ms) / 1000ull;
                line += (secs == 0) ? "  now" : ("  " + std::to_string(secs) + "s");
            }
            snap.lines.push_back(std::move(line));
        }
        return snap;
    }

    size_t history_size() const {
        std::lock_guard<std::mutex> lk(mu_);
        return history_.size();
    }

private:
    void push_entry_locked(ReasonEntry e) {
        history_.push_front(std::move(e));
        while (history_.size() > kMaxHistory) history_.pop_back();
    }

    void trigger_popup_locked(uint64_t now_ms, bool manual, int32_t lvl_before, int32_t lvl_after, int32_t cond) {
        last_trigger_ms_ = now_ms;
        last_was_manual_ = manual;
        popup_level_before_ = lvl_before;
        popup_level_after_ = (lvl_after >= 0) ? lvl_after : ctx_.temp_level;
        popup_cond_ = cond;
        prev_level_seen_ = popup_level_after_;
    }

    static bool recent(uint64_t now_ms, uint64_t evt_ms, uint64_t window_ms) {
        return evt_ms != 0 && now_ms >= evt_ms && (now_ms - evt_ms) <= window_ms;
    }

    std::string derive_label_locked(
        uint64_t now_ms,
        uint32_t reason_hash,
        float delta,
        int32_t condition,
        const std::unordered_map<uint32_t, std::string>& custom_labels
    ) const {
        if (reason_hash != 0) {
            auto it = custom_labels.find(reason_hash);
            if (it != custom_labels.end() && !it->second.empty()) {
                return it->second;
            }
        }
        if (condition == 3) {
            return "Locked as Irredeemable";
        }
        if (recent(now_ms, ctx_.last_stealth_ms, 4000) && delta >= 0.0f) {
            return "Stealth / quiet approach";
        }
        if (recent(now_ms, ctx_.last_witness_ms, 4000)) {
            return (delta > 0.0f) ? "Witness avoided / kept clean" : "Witness reported crime";
        }
        if (recent(now_ms, ctx_.last_wanted_up_ms, 5000)) {
            return "Wanted level escalated";
        }
        if (recent(now_ms, ctx_.last_wanted_down_ms, 5000) && delta >= 0.0f) {
            return "Evaded law / heat cleared";
        }
        if (recent(now_ms, ctx_.last_shot_ms, 4000)) {
            if (recent(now_ms, ctx_.last_law_aware_ms, 4000)) return "Gunfire during law pursuit";
            return (delta < 0.0f) ? "Lethal force / gunfire" : "Controlled gunfire";
        }
        if (recent(now_ms, ctx_.last_melee_ms, 4000)) {
            return (delta >= 0.0f) ? "Non-lethal / melee takedown" : "Aggressive melee assault";
        }
        if (recent(now_ms, ctx_.last_stolen_ms, 5000)) {
            return "Stolen vehicle activity";
        }
        if (recent(now_ms, ctx_.last_law_aware_ms, 4000)) {
            return (delta < 0.0f) ? "Aggressive law encounter" : "Low-profile law encounter";
        }
        if (delta > 0.05f) return "Restrained / professional action";
        if (delta < -0.05f) return "Aggressive / escalated action";
        return "Profile status updated";
    }

    mutable std::mutex mu_;
    GameplayContext ctx_;
    std::deque<ReasonEntry> history_;
    std::set<uint32_t> seen_hashes_;
    uint64_t last_delta_ms_ = 0;
    uint64_t last_trigger_ms_ = 0;
    bool last_was_manual_ = false;
    int32_t prev_level_seen_ = -1;
    int32_t popup_level_before_ = -1;
    int32_t popup_level_after_ = -1;
    int32_t popup_cond_ = 0;
};

} // namespace ccp
