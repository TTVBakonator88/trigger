#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/wrappers/includes.h"

#define NOMINMAX
#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

constexpr auto plugin_version = "0.1.0";

namespace {
constexpr const char* kGoalEvent = "Function TAGame.Ball_TA.OnHitGoal";
constexpr const char* kReplayBeginEvent = "Function GameEvent_Soccar_TA.ReplayPlayback.BeginState";
constexpr const char* kReplayEndEvent = "Function GameEvent_Soccar_TA.ReplayPlayback.EndState";
constexpr const char* kRoundStartEvent = "Function GameEvent_Soccar_TA.Active.StartRound";
constexpr const char* kMatchDestroyedEvent = "Function TAGame.GameEvent_Soccar_TA.Destroyed";

constexpr const char* kEnabledCvar = "grt_enabled";
constexpr const char* kLocalOnlyCvar = "grt_local_only";
constexpr const char* kHotkeyCvar = "grt_hotkey";
constexpr const char* kDelayMsCvar = "grt_delay_ms";
constexpr const char* kCooldownMsCvar = "grt_cooldown_ms";
constexpr const char* kDebugCvar = "grt_debug";

std::string trim(std::string value)
{
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), [](unsigned char ch) {
        return !std::isspace(ch);
    }));

    value.erase(std::find_if(value.rbegin(), value.rend(), [](unsigned char ch) {
        return !std::isspace(ch);
    }).base(), value.end());

    return value;
}

std::string toUpper(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

std::vector<std::string> splitHotkeySpec(const std::string& spec)
{
    std::vector<std::string> parts;
    std::stringstream stream(spec);
    std::string part;

    while (std::getline(stream, part, '+')) {
        part = trim(part);
        if (!part.empty()) {
            parts.push_back(toUpper(part));
        }
    }

    return parts;
}

void addInput(std::vector<INPUT>& inputs, WORD vk, bool keyUp)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.dwFlags = keyUp ? KEYEVENTF_KEYUP : 0;
    inputs.push_back(input);
}

struct ParsedHotkey {
    std::vector<WORD> modifiers;
    WORD key = 0;
    std::string normalized;
    std::string error;
    bool valid = false;
};
}  // namespace

class GoalReplayTrigger final : public BakkesMod::Plugin::BakkesModPlugin
{
public:
    void onLoad() override;
    void onUnload() override;

private:
    bool replayPlaybackActive_ = false;
    bool goalCheckPending_ = false;
    int lastKnownLocalGoals_ = -1;
    bool hasTriggeredOnce_ = false;
    std::chrono::steady_clock::time_point lastTriggerTime_{};

    void handleGoalEvent(const std::string& eventName);
    void handleReplayBegin(const std::string& eventName);
    void handleReplayEnd(const std::string& eventName);
    void handleRoundStart(const std::string& eventName);
    void handleMatchDestroyed(const std::string& eventName);
    void runDelayedGoalCheck(bool localOnly);
    void resetMatchState();
    void refreshLocalGoalBaseline();

    bool isEnabled() const;
    bool isLocalOnly() const;
    bool isDebugEnabled() const;
    int getDelayMs() const;
    int getCooldownMs() const;
    std::string getHotkeySpec() const;
    PriWrapper getLocalPri() const;
    ParsedHotkey parseHotkeySpec(const std::string& spec) const;
    bool sendConfiguredHotkey(const std::string& reason);
    void logDebug(const std::string& message) const;
    void registerCommands();
};

BAKKESMOD_PLUGIN(GoalReplayTrigger, "Triggers a Streamlabs replay hotkey after Rocket League goals", plugin_version, PLUGINTYPE_FREEPLAY)

void GoalReplayTrigger::onLoad()
{
    _globalCvarManager = cvarManager;

    cvarManager->registerCvar(kEnabledCvar, "1", "Enable automatic replay hotkey triggering.", true, true, 0.0f, true, 1.0f);
    cvarManager->registerCvar(kLocalOnlyCvar, "1", "Only trigger when the local player scores.", true, true, 0.0f, true, 1.0f);
    cvarManager->registerCvar(kHotkeyCvar, "CTRL+SHIFT+R", "The Streamlabs replay hotkey to send.");
    cvarManager->registerCvar(kDelayMsCvar, "350", "Delay in milliseconds before checking who scored.", true, true, 0.0f, true, 5000.0f);
    cvarManager->registerCvar(kCooldownMsCvar, "12000", "Minimum delay between replay triggers in milliseconds.", true, true, 0.0f, true, 60000.0f);
    cvarManager->registerCvar(kDebugCvar, "1", "Log extra plugin details to the BakkesMod console.", true, true, 0.0f, true, 1.0f);

    registerCommands();
    refreshLocalGoalBaseline();

    gameWrapper->HookEventPost(kGoalEvent, [this](std::string eventName) {
        handleGoalEvent(eventName);
    });
    gameWrapper->HookEventPost(kReplayBeginEvent, [this](std::string eventName) {
        handleReplayBegin(eventName);
    });
    gameWrapper->HookEventPost(kReplayEndEvent, [this](std::string eventName) {
        handleReplayEnd(eventName);
    });
    gameWrapper->HookEventPost(kRoundStartEvent, [this](std::string eventName) {
        handleRoundStart(eventName);
    });
    gameWrapper->HookEventPost(kMatchDestroyedEvent, [this](std::string eventName) {
        handleMatchDestroyed(eventName);
    });

    ParsedHotkey hotkey = parseHotkeySpec(getHotkeySpec());
    if (hotkey.valid) {
        LOG("Loaded GoalReplayTrigger with hotkey {}", hotkey.normalized);
    } else {
        LOG("Loaded GoalReplayTrigger but hotkey parsing failed: {}", hotkey.error);
    }
}

void GoalReplayTrigger::onUnload()
{
    gameWrapper->UnhookEventPost(kGoalEvent);
    gameWrapper->UnhookEventPost(kReplayBeginEvent);
    gameWrapper->UnhookEventPost(kReplayEndEvent);
    gameWrapper->UnhookEventPost(kRoundStartEvent);
    gameWrapper->UnhookEventPost(kMatchDestroyedEvent);
}

void GoalReplayTrigger::registerCommands()
{
    cvarManager->registerNotifier(
        "grt_test",
        [this](std::vector<std::string>) {
            sendConfiguredHotkey("manual test");
        },
        "Send the configured replay hotkey right now.",
        PERMISSION_ALL);

    cvarManager->registerNotifier(
        "grt_status",
        [this](std::vector<std::string>) {
            ParsedHotkey hotkey = parseHotkeySpec(getHotkeySpec());
            LOG(
                "enabled={}, local_only={}, hotkey=\"{}\", delay_ms={}, cooldown_ms={}, baseline_goals={}, replay_active={}, pending_check={}",
                isEnabled(),
                isLocalOnly(),
                hotkey.valid ? hotkey.normalized : getHotkeySpec(),
                getDelayMs(),
                getCooldownMs(),
                lastKnownLocalGoals_,
                replayPlaybackActive_,
                goalCheckPending_);

            if (!hotkey.valid) {
                LOG("Hotkey parse error: {}", hotkey.error);
            }
        },
        "Print the current GoalReplayTrigger settings and state.",
        PERMISSION_ALL);

    cvarManager->registerNotifier(
        "grt_refresh",
        [this](std::vector<std::string>) {
            refreshLocalGoalBaseline();
            LOG("Refreshed local goal baseline to {}", lastKnownLocalGoals_);
        },
        "Refresh the saved local goal count baseline.",
        PERMISSION_ALL);
}

void GoalReplayTrigger::handleGoalEvent(const std::string&)
{
    if (!isEnabled()) {
        return;
    }

    if (replayPlaybackActive_) {
        logDebug("Ignoring goal event because replay playback is active.");
        return;
    }

    if (goalCheckPending_) {
        logDebug("Ignoring duplicate goal event while a goal check is already pending.");
        return;
    }

    goalCheckPending_ = true;
    const bool localOnly = isLocalOnly();
    const float delaySeconds = static_cast<float>(getDelayMs()) / 1000.0f;

    logDebug("Goal event received. Scheduling delayed scorer check.");

    gameWrapper->SetTimeout(
        [this, localOnly](GameWrapper*) {
            runDelayedGoalCheck(localOnly);
        },
        delaySeconds);
}

void GoalReplayTrigger::handleReplayBegin(const std::string&)
{
    replayPlaybackActive_ = true;
    logDebug("Replay playback started.");
}

void GoalReplayTrigger::handleReplayEnd(const std::string&)
{
    replayPlaybackActive_ = false;
    logDebug("Replay playback ended.");
}

void GoalReplayTrigger::handleRoundStart(const std::string&)
{
    replayPlaybackActive_ = false;
    goalCheckPending_ = false;
    refreshLocalGoalBaseline();
    logDebug("Round started. Goal baseline refreshed.");
}

void GoalReplayTrigger::handleMatchDestroyed(const std::string&)
{
    resetMatchState();
    logDebug("Match ended. Internal state reset.");
}

void GoalReplayTrigger::runDelayedGoalCheck(bool localOnly)
{
    goalCheckPending_ = false;

    const auto now = std::chrono::steady_clock::now();
    const auto cooldown = std::chrono::milliseconds(getCooldownMs());
    if (hasTriggeredOnce_ && now - lastTriggerTime_ < cooldown) {
        logDebug("Skipping trigger because cooldown is still active.");
        refreshLocalGoalBaseline();
        return;
    }

    PriWrapper localPri = getLocalPri();
    if (!localPri) {
        logDebug("Skipping trigger because local PRI is unavailable.");
        lastKnownLocalGoals_ = -1;
        return;
    }

    const int currentGoals = localPri.GetMatchGoals();
    const bool scoredLocally = lastKnownLocalGoals_ >= 0 && currentGoals > lastKnownLocalGoals_;
    const bool shouldTrigger = !localOnly || scoredLocally;

    logDebug(
        "Delayed goal check: local_only=" + std::to_string(localOnly ? 1 : 0) +
        ", baseline_goals=" + std::to_string(lastKnownLocalGoals_) +
        ", current_goals=" + std::to_string(currentGoals) +
        ", scored_locally=" + std::to_string(scoredLocally ? 1 : 0));

    lastKnownLocalGoals_ = currentGoals;

    if (!shouldTrigger) {
        return;
    }

    if (sendConfiguredHotkey(localOnly ? "local goal" : "any goal")) {
        hasTriggeredOnce_ = true;
        lastTriggerTime_ = now;
    }
}

void GoalReplayTrigger::resetMatchState()
{
    replayPlaybackActive_ = false;
    goalCheckPending_ = false;
    lastKnownLocalGoals_ = -1;
    hasTriggeredOnce_ = false;
}

void GoalReplayTrigger::refreshLocalGoalBaseline()
{
    PriWrapper localPri = getLocalPri();
    if (!localPri) {
        lastKnownLocalGoals_ = -1;
        return;
    }

    lastKnownLocalGoals_ = localPri.GetMatchGoals();
}

bool GoalReplayTrigger::isEnabled() const
{
    CVarWrapper cvar = cvarManager->getCvar(kEnabledCvar);
    return cvar && cvar.getBoolValue();
}

bool GoalReplayTrigger::isLocalOnly() const
{
    CVarWrapper cvar = cvarManager->getCvar(kLocalOnlyCvar);
    return !cvar || cvar.getBoolValue();
}

bool GoalReplayTrigger::isDebugEnabled() const
{
    CVarWrapper cvar = cvarManager->getCvar(kDebugCvar);
    return cvar && cvar.getBoolValue();
}

int GoalReplayTrigger::getDelayMs() const
{
    CVarWrapper cvar = cvarManager->getCvar(kDelayMsCvar);
    return cvar ? std::max(0, cvar.getIntValue()) : 350;
}

int GoalReplayTrigger::getCooldownMs() const
{
    CVarWrapper cvar = cvarManager->getCvar(kCooldownMsCvar);
    return cvar ? std::max(0, cvar.getIntValue()) : 12000;
}

std::string GoalReplayTrigger::getHotkeySpec() const
{
    CVarWrapper cvar = cvarManager->getCvar(kHotkeyCvar);
    return cvar ? cvar.getStringValue() : "CTRL+SHIFT+R";
}

PriWrapper GoalReplayTrigger::getLocalPri() const
{
    if (!gameWrapper) {
        return {};
    }

    PlayerControllerWrapper playerController = gameWrapper->GetPlayerController();
    if (!playerController) {
        return {};
    }

    return playerController.GetPRI();
}

ParsedHotkey GoalReplayTrigger::parseHotkeySpec(const std::string& spec) const
{
    static const std::unordered_map<std::string, WORD> namedKeys = {
        {"SPACE", VK_SPACE},
        {"TAB", VK_TAB},
        {"ENTER", VK_RETURN},
        {"RETURN", VK_RETURN},
        {"ESC", VK_ESCAPE},
        {"ESCAPE", VK_ESCAPE},
        {"BACKSPACE", VK_BACK},
        {"DELETE", VK_DELETE},
        {"DEL", VK_DELETE},
        {"INSERT", VK_INSERT},
        {"INS", VK_INSERT},
        {"HOME", VK_HOME},
        {"END", VK_END},
        {"PAGEUP", VK_PRIOR},
        {"PGUP", VK_PRIOR},
        {"PAGEDOWN", VK_NEXT},
        {"PGDN", VK_NEXT},
        {"LEFT", VK_LEFT},
        {"RIGHT", VK_RIGHT},
        {"UP", VK_UP},
        {"DOWN", VK_DOWN},
    };

    ParsedHotkey parsed;
    std::vector<std::string> parts = splitHotkeySpec(spec);
    if (parts.empty()) {
        parsed.error = "Hotkey is empty.";
        return parsed;
    }

    for (const std::string& part : parts) {
        if (part == "CTRL" || part == "CONTROL") {
            if (std::find(parsed.modifiers.begin(), parsed.modifiers.end(), VK_LCONTROL) == parsed.modifiers.end()) {
                parsed.modifiers.push_back(VK_LCONTROL);
            }
            continue;
        }

        if (part == "SHIFT") {
            if (std::find(parsed.modifiers.begin(), parsed.modifiers.end(), VK_LSHIFT) == parsed.modifiers.end()) {
                parsed.modifiers.push_back(VK_LSHIFT);
            }
            continue;
        }

        if (part == "ALT") {
            if (std::find(parsed.modifiers.begin(), parsed.modifiers.end(), VK_LMENU) == parsed.modifiers.end()) {
                parsed.modifiers.push_back(VK_LMENU);
            }
            continue;
        }

        if (part == "WIN" || part == "WINDOWS" || part == "CMD" || part == "SUPER") {
            if (std::find(parsed.modifiers.begin(), parsed.modifiers.end(), VK_LWIN) == parsed.modifiers.end()) {
                parsed.modifiers.push_back(VK_LWIN);
            }
            continue;
        }

        if (parsed.key != 0) {
            parsed.error = "Only one non-modifier key is supported.";
            return parsed;
        }

        if (part.size() == 1 && std::isalnum(static_cast<unsigned char>(part[0]))) {
            parsed.key = static_cast<WORD>(part[0]);
            continue;
        }

        if (part.size() >= 2 && part[0] == 'F') {
            const int functionIndex = std::atoi(part.substr(1).c_str());
            if (functionIndex >= 1 && functionIndex <= 24) {
                parsed.key = static_cast<WORD>(VK_F1 + functionIndex - 1);
                continue;
            }
        }

        auto namedKey = namedKeys.find(part);
        if (namedKey != namedKeys.end()) {
            parsed.key = namedKey->second;
            continue;
        }

        parsed.error = "Unsupported key token: " + part;
        return parsed;
    }

    if (parsed.key == 0) {
        parsed.error = "Hotkey is missing a main key.";
        return parsed;
    }

    parsed.valid = true;

    std::ostringstream normalized;
    bool first = true;
    for (WORD modifier : parsed.modifiers) {
        if (!first) {
            normalized << "+";
        }

        if (modifier == VK_LCONTROL) {
            normalized << "CTRL";
        } else if (modifier == VK_LSHIFT) {
            normalized << "SHIFT";
        } else if (modifier == VK_LMENU) {
            normalized << "ALT";
        } else if (modifier == VK_LWIN) {
            normalized << "WIN";
        }
        first = false;
    }

    if (!first) {
        normalized << "+";
    }

    if (parsed.key >= 'A' && parsed.key <= 'Z') {
        normalized << static_cast<char>(parsed.key);
    } else if (parsed.key >= '0' && parsed.key <= '9') {
        normalized << static_cast<char>(parsed.key);
    } else if (parsed.key >= VK_F1 && parsed.key <= VK_F24) {
        normalized << "F" << (parsed.key - VK_F1 + 1);
    } else {
        for (const auto& [name, vk] : namedKeys) {
            if (vk == parsed.key) {
                normalized << name;
                break;
            }
        }
    }

    parsed.normalized = normalized.str();
    return parsed;
}

bool GoalReplayTrigger::sendConfiguredHotkey(const std::string& reason)
{
    ParsedHotkey parsed = parseHotkeySpec(getHotkeySpec());
    if (!parsed.valid) {
        LOG("Cannot send replay hotkey. {}", parsed.error);
        return false;
    }

    std::vector<INPUT> inputs;
    inputs.reserve(parsed.modifiers.size() * 2 + 2);

    for (WORD modifier : parsed.modifiers) {
        addInput(inputs, modifier, false);
    }
    addInput(inputs, parsed.key, false);
    addInput(inputs, parsed.key, true);
    for (auto it = parsed.modifiers.rbegin(); it != parsed.modifiers.rend(); ++it) {
        addInput(inputs, *it, true);
    }

    const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    if (sent != inputs.size()) {
        LOG("SendInput failed while sending {} hotkey {}. Windows error={}", reason, parsed.normalized, GetLastError());
        return false;
    }

    LOG("Sent replay hotkey {} for {}.", parsed.normalized, reason);
    return true;
}

void GoalReplayTrigger::logDebug(const std::string& message) const
{
    if (isDebugEnabled()) {
        LOG("{}", message);
    }
}
