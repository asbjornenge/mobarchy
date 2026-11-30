// Mobarchy's Hyprland plugin (ADR 0045): the screen turns as the device does, and what is in
// view stays in view when the monitor showing it goes (a fold).
//
// A turn is a change of a monitor's transform (the device's rotation hook rewrites the monitor
// rules and reloads them, ADR 0020). Hyprland applies it at once: the apps then draw at the new
// size and the picture jumps. Here, for a moment after, each frame as Hyprland has drawn it
// (live, in the new orientation) is turned back to where the screen was and eases round to
// rest, shrunk to fit while it is crosswise: the screen seems to turn, as a phone's does.
//
// A fold is one panel off and the other on. Hyprland shows the other's first frames as they
// come: the app at its old size, then laid out again, a jump or two. Here the panel that takes
// over arrives: dark for a moment (the app lays itself out unseen), then the picture comes
// forward, growing into a bigger panel (opened) or settling onto a smaller one (closed).
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/managers/EventManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/devices/ITouch.hpp>
#include <hyprland/src/protocols/TextInputV3.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopTimer.hpp>
#include <hyprland/src/config/values/types/IntValue.hpp>
#include <hyprland/src/desktop/Workspace.hpp>
#include <hyprland/src/desktop/view/Window.hpp>
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/render/Renderbuffer.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/state/WorkspacePlacementController.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <string>

using namespace Render;

namespace {

HANDLE g_handle = nullptr;
SP<Config::Values::CIntValue> g_duration;   // ms

struct Turn {
    std::chrono::steady_clock::time_point start;
    double from = 0;        // radians the picture starts turned by
    double fit = 1;         // its scale then (crosswise: fitted in)
};
std::map<std::string, wl_output_transform> g_before;    // transforms as they were before a reload
std::map<std::string, Turn> g_turns;                     // monitors turning now
struct Arrival {
    std::chrono::steady_clock::time_point asked;    // when the panel was seen to take over
    // its first frame: a panel takes a while to come on, and nothing before that is seen
    std::optional<std::chrono::steady_clock::time_point> first;
    // what it is to show (known once the fold is followed), and from what scale
    std::optional<WORKSPACEID> workspace;
    double from = 0.9;
    // the shell's surfaces the panel before it had (by namespace): the shell makes them again
    // on this one, a while after it is on, and they take their room from the app
    std::set<std::string> layers;
    // since when all of it has been as it should, and the picture comes forward from here on:
    // dark until then
    std::optional<std::chrono::steady_clock::time_point> steady;
    std::optional<std::chrono::steady_clock::time_point> forward;
};
std::map<std::string, Arrival> g_arrivals;               // monitors taking over now
SP<Config::Values::CIntValue> g_arriveMs;                // how long the picture takes to come forward (ms)
SP<Config::Values::CIntValue> g_arriveHoldMs;            // dark at least this long from its first frame (ms)
std::chrono::steady_clock::time_point g_layoutChanged;   // the last change of monitors
constexpr auto ArriveQuiet = std::chrono::milliseconds(150);   // no change of monitors for this long: settled
constexpr auto ArriveSteady = std::chrono::milliseconds(60);   // and all as it should for this long
constexpr auto ArriveMax   = std::chrono::milliseconds(2000);  // dark no longer than this, whatever the app does
struct Shown {
    std::string monitor;
    WORKSPACEID workspace;
    double      area = 0;   // the monitor's size (logical px²): a bigger one after it is an opening
};
std::optional<Shown> g_shown;                            // in view before a reload
std::set<std::string> g_shownLayers;                     // and the layer surfaces on it
// the layer surfaces each monitor had when last in view: the panels differ (an inset beside
// one's bezel, say), and a surface the panel taking over never has is not waited for
std::map<std::string, std::set<std::string>> g_layersLast;
std::set<std::string> g_lit;                             // monitors that drew a frame since they came on
std::vector<CHyprSignalListener> g_listeners;
SP<SHyprCtlCommand> g_textInputCommand;
SP<CEventLoopTimer>              g_tick;                 // asks for the turning monitors' frames

// (a frame asked for while one is out can be lost, on the inner screen at least: frames are
// asked for on a clock, and for a moment after the turn, so the last, plain one is drawn)
constexpr auto Tick = std::chrono::milliseconds(8);
constexpr auto Tail = std::chrono::milliseconds(150);

double elapsed(const Turn& t)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t.start).count();
}

double progress(const Turn& t)
{
    return std::clamp(elapsed(t) / std::max<int64_t>(1, g_duration->value()), 0.0, 1.0);
}

void tick()
{
    for (auto it = g_turns.begin(); it != g_turns.end();)
        if (elapsed(it->second) > g_duration->value() + std::chrono::duration<double, std::milli>(Tail).count())
            it = g_turns.erase(it);
        else
            ++it;
    const auto now = std::chrono::steady_clock::now();
    for (auto it = g_arrivals.begin(); it != g_arrivals.end();) {
        const auto& a    = it->second;
        const bool  done = a.forward ? std::chrono::duration<double, std::milli>(now - *a.forward).count()
                                           > g_arriveMs->value() + std::chrono::duration<double, std::milli>(Tail).count()
                                     : now - a.asked > std::chrono::seconds(6);     // (it never drew: let go)
        it = done ? g_arrivals.erase(it) : std::next(it);
    }
    if (g_turns.empty() && g_arrivals.empty()) {
        g_pHyprRenderer->m_directScanoutBlocked = false;
        return;
    }
    for (const auto& m : State::monitorState()->monitors())
        if (g_turns.contains(m->m_name) || g_arrivals.contains(m->m_name))
            g_pHyprRenderer->damageMonitor(m);
    g_tick->updateTimeout(Tick);
}

// Draws the frame as rendered so far (the whole pass before it) turned and scaled about the
// middle, black around (and through it, less than opaque): the last element of the frame.
class CTurnElement : public IPassElement {
  public:
    CTurnElement(double angle, double scale, double alpha = 1) : m_angle(angle), m_scale(scale), m_alpha(alpha) {}

    std::vector<UP<IPassElement>> draw() override
    {
        const auto& rd  = g_pHyprRenderer->m_renderData;
        const auto  mon = rd.pMonitor.lock();
        auto*       from = rd.currentFB ? dynamic_cast<GL::CGLFramebuffer*>(rd.currentFB.get()) : nullptr;
        const auto  copy = mon ? mon->resources()->getUnusedWorkBuffer() : nullptr;
        auto*       to   = copy ? dynamic_cast<GL::CGLFramebuffer*>(copy.get()) : nullptr;
        if (!from || !to)
            return {};
        // the frame so far, pixel for pixel (a blit: drawing it through Hyprland's texture
        // functions left the copy empty)
        const auto px = rd.currentFB->m_size;
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, from->getFBID());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to->getFBID());
        glBlitFramebuffer(0, 0, px.x, px.y, 0, 0, px.x, px.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        g_pHyprRenderer->bindFB(rd.currentFB);

        // black, then the copy turned (in the monitor's own coordinates: with its transform,
        // as the frame is finally put on the output)
        const auto size = mon->m_transformedSize;
        GL::g_pHyprOpenGL->renderRect({0, 0, size.x, size.y}, CHyprColor(0, 0, 0, 1), {});
        CBox turned = {size.x * (1 - m_scale) / 2, size.y * (1 - m_scale) / 2, size.x * m_scale, size.y * m_scale};
        turned.rot  = m_angle;
        g_pHyprRenderer->pushMonitorTransformEnabled(true);
        if (m_alpha > 0.001)
            GL::g_pHyprOpenGL->renderTexture(copy->getTexture(), turned, {.a = float(m_alpha)});
        g_pHyprRenderer->popMonitorTransformEnabled();
        return {};
    }
    bool             needsLiveBlur() override { return false; }
    bool             needsPrecomputeBlur() override { return false; }
    const char*      passName() override { return "CTurnElement"; }
    ePassElementType type() override { return EK_CUSTOM; }
    bool             undiscardable() override { return true; }
    bool             disableSimplification() override { return true; }

  private:
    double m_angle, m_scale, m_alpha;
};

std::set<std::string> layersOn(PHLMONITOR mon)
{
    std::set<std::string> names;
    for (const auto& level : mon->m_layerSurfaceLayers)
        for (const auto& l : level)
            if (l && l->m_mapped)
                names.insert(l->m_namespace);
    return names;
}

void remember()
{
    g_before.clear();
    for (const auto& m : State::monitorState()->monitors())
        g_before[m->m_name] = m->m_transform;
    if (const auto mon = Desktop::focusState()->monitor(); mon && mon->m_activeWorkspace) {
        g_shown       = Shown{mon->m_name, mon->m_activeWorkspace->m_id, mon->m_size.x * mon->m_size.y};
        g_shownLayers = layersOn(mon);
        // (not of a panel still arriving: a fold is a few reloads, and its surfaces aren't back)
        if (!g_arrivals.contains(mon->m_name))
            g_layersLast[mon->m_name] = g_shownLayers;
    }
}

// A panel coming on is given a black picture to start with. Hyprland hands the modeset a
// buffer from the swapchain as it is: what the panel showed the last time it was on, there
// until the first frame is drawn (some 50 ms on the phone: a glimpse of another time).
void firstBuffer(PHLMONITOR mon)
{
    if (!mon || !mon->m_output || !mon->m_output->swapchain || g_lit.contains(mon->m_name))
        return;
    if (!mon->m_output->state->state().enabled)
        return;
    const auto buffer = mon->m_output->swapchain->next(nullptr);
    if (!buffer)
        return;
    GL::g_pHyprOpenGL->makeEGLCurrent();
    SP<IRenderbuffer> to;
    try {
        to = g_pHyprRenderer->getOrCreateRenderbuffer(buffer, mon->m_drmFormat);
    } catch (std::exception&) {}
    if (!to || !to->good()) {
        mon->m_output->swapchain->rollback();
        return;
    }
    to->bind();
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();     // (once, as a panel comes on: the modeset doesn't wait for the drawing)
    to->unbind();
    mon->m_output->state->setBuffer(buffer);
}

// After a reload took away the monitor in view (a fold: one panel off, the other on, in one
// step), what it showed is shown on the one left, before a frame is drawn. Hyprland shows
// the workspace a monitor last had when it comes back, as for a screen plugged in again: on
// a fold, an app from the time before, then a jump.
void follow()
{
    if (!g_shown)
        return;
    const auto& mons = State::monitorState()->monitors();
    // (the reload's monitor rules are applied after it, and the layout may change in between)
    if (std::ranges::any_of(mons, [](const auto& m) { return m->m_name == g_shown->monitor; }))
        return;
    const auto   ws  = State::workspaceState()->query().id(g_shown->workspace).run();
    const double was = g_shown->area;
    g_shown.reset();
    auto target = Desktop::focusState()->monitor();
    if (!target || !target->m_enabled)
        target = mons.empty() ? nullptr : mons.front();
    if (!ws || !target)
        return;
    // (the other workspaces too: a monitor turned off before the other was on has no monitor
    // to hand them to, and they stay with it, out of reach)
    for (const auto& w : State::workspaceState()->workspacesCopy()) {
        const auto on = w->m_monitor.lock();
        if (!w->m_isSpecialWorkspace && (!on || !on->m_enabled))
            State::workspacePlacementController()->moveWorkspaceToMonitor(w, target, true);
    }
    State::workspacePlacementController()->moveWorkspaceToMonitor(ws, target, true);
    Desktop::focusState()->rawMonitorFocus(target);
    target->changeWorkspace(ws, false, true, false);
    // (and its window has the focus: shown already, the change of workspace is nothing and
    // gives none, and the focus stays where moving the workspaces left it, with a window not
    // in view, which a request to activate it then takes as done: home stayed away)
    auto window = ws->getLastFocusedWindow();
    if (!window)
        window = ws->getFocusCandidate();
    if (window && Desktop::focusState()->window() != window)
        Desktop::focusState()->fullWindowFocus(window, Desktop::FOCUS_REASON_WORKSPACE_CHANGE);
    // and the panel arrives: opened onto a bigger one the picture grows into it, closed onto a
    // smaller one it settles down on it
    const double area = target->m_size.x * target->m_size.y;
    auto& arrival = g_arrivals.try_emplace(target->m_name, Arrival{std::chrono::steady_clock::now()}).first->second;
    arrival.workspace = ws->m_id;
    arrival.layers    = g_shownLayers;
    if (const auto last = g_layersLast.find(target->m_name); last != g_layersLast.end())
        std::erase_if(arrival.layers, [&](const auto& name) { return !last->second.contains(name); });
    arrival.from      = area >= was ? 0.9 : 1.08;
    g_pHyprRenderer->m_directScanoutBlocked = true;
    g_pHyprRenderer->damageMonitor(target);
    g_tick->updateTimeout(Tick);
}

// After a reload: the monitors whose transform changed start turning.
void compare()
{
    for (const auto& m : State::monitorState()->monitors()) {
        const auto was = g_before.find(m->m_name);
        if (was == g_before.end() || was->second == m->m_transform)
            continue;
        // quarter turns from the old transform to the new (wl_output: counter-clockwise),
        // the shorter way round
        int quarters = ((int(m->m_transform) & 3) - (int(was->second) & 3) + 4) % 4;
        if (quarters == 3)
            quarters = -1;
        const double ratio = m->m_transformedSize.x / std::max(1.0, m->m_transformedSize.y);
        g_turns[m->m_name] = {std::chrono::steady_clock::now(), quarters * std::numbers::pi / 2,
                              quarters % 2 ? std::min(ratio, 1 / ratio) : 1.0};
        g_pHyprRenderer->m_directScanoutBlocked = true;
        g_pHyprRenderer->damageMonitor(m);
        g_tick->updateTimeout(Tick);
    }
    g_before.clear();
}

// (a whole frame each time while turning)
void pre(PHLMONITOR mon)
{
    // A reload is under way and this is not the monitor that was in view: the panel taking
    // over. Dark from its very first frame, before the fold is followed (Hyprland shows it the
    // workspace it last had first: a glimpse of home before the app, on the phone).
    if (mon && g_shown && mon->m_name != g_shown->monitor && !g_arrivals.contains(mon->m_name)) {
        g_arrivals[mon->m_name] = Arrival{std::chrono::steady_clock::now()};
        g_pHyprRenderer->m_directScanoutBlocked = true;
        g_tick->updateTimeout(Tick);
    }
    if (mon && (g_turns.contains(mon->m_name) || g_arrivals.contains(mon->m_name)))
        mon->m_forceFullFrames = std::max(mon->m_forceFullFrames, 1);
}

// The panel taking over shows what it should, as it should: the workspace that was in view,
// the shell's surfaces back around it, its window drawn at the size it has here (the app has
// laid itself out again).
bool asItShould(PHLMONITOR mon, const Arrival& a)
{
    if (!a.workspace || !mon->m_activeWorkspace || mon->m_activeWorkspace->m_id != *a.workspace)
        return false;
    if (!std::ranges::includes(layersOn(mon), a.layers))
        return false;
    auto window = mon->m_activeWorkspace->getLastFocusedWindow();
    if (!window)
        window = mon->m_activeWorkspace->getFocusCandidate();
    if (!window)
        return true;
    const auto surface = window->wlSurface() ? window->wlSurface()->resource() : nullptr;
    if (!window->m_isMapped || !surface)
        return false;
    const auto drawn = surface->m_current.size;
    const auto goal  = window->sizeAnimation()->goal();
    return std::abs(drawn.x - goal.x) < 2 && std::abs(drawn.y - goal.y) < 2;
}

// And it has been so for a moment, the monitors not changed for one either (a fold is a few
// reloads), and the panel given time to come on.
bool settled(PHLMONITOR mon, Arrival& a, std::chrono::steady_clock::time_point now)
{
    if (now - *a.first > ArriveMax)
        return true;
    if (!asItShould(mon, a)) {
        a.steady.reset();
        return false;
    }
    if (!a.steady)
        a.steady = now;
    return now - *a.steady >= ArriveSteady && now - *a.first >= std::chrono::milliseconds(g_arriveHoldMs->value())
        && now - g_layoutChanged >= ArriveQuiet;
}

void stage(eRenderStage stage)
{
    if (stage != RENDER_LAST_MOMENT)
        return;
    const auto mon = g_pHyprRenderer->m_renderData.pMonitor.lock();
    if (mon)
        g_lit.insert(mon->m_name);
    if (const auto arrival = mon ? g_arrivals.find(mon->m_name) : g_arrivals.end(); arrival != g_arrivals.end()) {
        auto&      a   = arrival->second;
        const auto now = std::chrono::steady_clock::now();
        if (!a.first)
            a.first = now;
        if (!a.forward && settled(mon, a, now)) {
            a.forward = now;
            // (on the event socket, for whoever times a fold: the monitor, and how long it was dark)
            g_pEventManager->postEvent(SHyprIPCEvent{
                "mobarchyarrived", std::format("{},{}", mon->m_name, std::chrono::duration_cast<std::chrono::milliseconds>(now - *a.first).count())});
        }
        const double p = a.forward ? std::clamp(std::chrono::duration<double, std::milli>(now - *a.forward).count()
                                                    / std::max<int64_t>(1, g_arriveMs->value()), 0.0, 1.0)
                                   : 0.0;
        if (p < 1) {
            const double ease = 1 - std::pow(1 - p, 3);
            g_pHyprRenderer->m_renderPass.add(makeUnique<CTurnElement>(0, a.from + (1 - a.from) * ease, ease));
        }
        return;
    }
    const auto it  = mon ? g_turns.find(mon->m_name) : g_turns.end();
    if (it == g_turns.end())
        return;
    const double p = progress(it->second);
    if (p >= 1)
        return;
    const double ease  = 1 - std::pow(1 - p, 3);
    const double angle = it->second.from * (1 - ease);
    const double scale = it->second.fit + (1 - it->second.fit) * ease;
    g_pHyprRenderer->m_renderPass.add(makeUnique<CTurnElement>(angle, scale));
}

// --- a finger held still on an app: said to the shell (ADR 0056) ---------------------------
//
// The shell's copy and paste come up where a finger is held, in every app, and the shell
// doesn't see touches on other clients' windows. One finger, down for hold_ms without
// moving more than a little, on a window (not on the shell's own surfaces: its keyboard's
// keys are held too): "mobarchyhold>>MONITOR,x,y" on the event socket, in the monitor's
// logical pixels. The touch itself goes on to the app untouched.
struct Hold {
    int32_t       id;
    Vector2D      start, at;    // logical px on the monitor
    std::string   monitor;
};
std::optional<Hold>          g_hold;
std::optional<int32_t>       g_heldId;      // the finger whose hold was told, until it lifts
std::set<int32_t>            g_fingers;
SP<CEventLoopTimer>          g_holdTimer;
SP<Config::Values::CIntValue> g_holdMs;
constexpr double HoldSlop = 14;     // logical px a held finger may wander

void mendTextInputs();

void touchDown(const ITouch::SDownEvent& e)
{
    mendTextInputs();
    g_fingers.insert(e.touchID);
    g_heldId.reset();
    g_hold.reset();
    g_holdTimer->updateTimeout(std::nullopt);
    if (g_fingers.size() != 1)
        return;
    auto mon = e.device && !e.device->m_boundOutput.empty() ? State::monitorState()->query().name(e.device->m_boundOutput).run() : nullptr;
    if (!mon)
        mon = Desktop::focusState()->monitor();
    if (!mon)
        return;
    const Vector2D at = e.pos * mon->m_size;
    g_hold = Hold{e.touchID, at, at, mon->m_name};
    g_holdTimer->updateTimeout(std::chrono::milliseconds(std::max<int64_t>(100, g_holdMs->value())));
}

void touchMotion(const ITouch::SMotionEvent& e)
{
    if (!g_hold || g_hold->id != e.touchID)
        return;
    const auto mon = State::monitorState()->query().name(g_hold->monitor).run();
    if (!mon)
        return;
    g_hold->at = e.pos * mon->m_size;
    if (g_hold->at.distance(g_hold->start) > HoldSlop) {
        g_hold.reset();
        g_holdTimer->updateTimeout(std::nullopt);
    }
}

// A finger lifted from an app that wasn't a hold: a touch somewhere, "mobarchytouch>>" (the
// shell takes its bubble away: the owner looked elsewhere, or let go of what was selected).
void touchUp(int32_t id)
{
    const bool only = g_fingers.size() == 1 && g_fingers.contains(id);
    g_fingers.erase(id);
    if (g_hold && g_hold->id == id) {
        g_hold.reset();
        g_holdTimer->updateTimeout(std::nullopt);
    }
    if (g_heldId == id) {       // (the hold's own finger, lifted: the bubble it brought stays)
        g_heldId.reset();
        return;
    }
    if (only && g_pInputManager->m_touchData.touchFocusWindow.lock())
        g_pEventManager->postEvent(SHyprIPCEvent{"mobarchytouch", ""});
}

void held()
{
    if (!g_hold)
        return;
    const Hold hold = *g_hold;
    g_hold.reset();
    if (!g_pInputManager->m_touchData.touchFocusWindow.lock())
        return;
    g_heldId = hold.id;
    g_pEventManager->postEvent(SHyprIPCEvent{
        "mobarchyhold", std::format("{},{},{}", hold.monitor, int(std::lround(hold.at.x)), int(std::lround(hold.at.y)))});
}

// --- a text field of the app in front is told it is in front -------------------------------
//
// Hyprland tells an app's text input that its window has the keyboard ("enter") when the
// keyboard's focus changes, and the app says which field is being typed in only after
// that. An app that makes its text input once its window already has the focus (a web app
// just started; any app after its input method support starts late) is never told: the
// input method stays off for it until the owner switches to another app and back. The
// shell's keyboard was fine (it shows on a tap), but what asks "is a field active" was
// not: the emoji picker said "tap a text field first" with the cursor blinking in one, and
// the paste bubble didn't come. So a text input made by the app in front is told at once:
// the focus is taken from the relay and given again, which enters every text input of the
// app.
void textInputMade(WP<CTextInputV3> made)
{
    const auto input = made.lock();
    const auto focus = Desktop::focusState()->surface();
    if (!input || !focus || input->client() != focus->client())
        return;
    g_pInputManager->m_relay.onKeyboardFocus(nullptr);
    g_pInputManager->m_relay.onKeyboardFocus(focus);
}

// The same, found broken in other ways than a text input made late: Hyprland enters an app's
// text inputs only when the keyboard's focus *changes* to its surface, and takes them off it
// when the surface is unmapped. A window that is unmapped and mapped again with the focus
// still its own (Qt's, when the screen it was on goes: the phone folded or unfolded) is not
// entered again, and neither is anything while no input method was there. The owner then
// types in a field that "is not there" (2026-11-16, on the inner screen, once more) until
// he goes to another app and back. So whenever the owner does something (a touch, a key, a
// click) or the windows or screens change, it is looked at: the surface with the focus has
// no text input on it and there is an input method: the focus is given again, which enters
// what the app has. An app with no text input at all: nothing comes of it, and nothing is
// sent.
void mendTextInputs()
{
    const auto focus = Desktop::focusState()->surface();
    auto&      relay = g_pInputManager->m_relay;
    if (!focus || relay.m_inputMethod.expired() || relay.getFocusedTextInput())
        return;
    relay.onKeyboardFocus(nullptr);
    relay.onKeyboardFocus(focus);
}

// "mobarchy-textinput" (hyprctl, the shell's emoji picker with no field found): how the app in
// front's text inputs stand, then the focus given again, which enters them all and lets the app
// say again which field is typed in. As switching to another app and back, which brought the
// field back when it was gone after the phone had been left a while (the picker said "tap a
// text field first" with the cursor in one, 2026-11-30): with a text input on the surface,
// which mendTextInputs leaves alone.
std::string textInputCommand(eHyprCtlOutputFormat, std::string)
{
    const auto focus = Desktop::focusState()->surface();
    auto&      relay = g_pInputManager->m_relay;
    CTextInput*       focused = relay.getFocusedTextInput();
    const std::string state   = std::format("focus:{} inputmethod:{} textinput:{} enabled:{}", focus ? 1 : 0,
                                            relay.m_inputMethod.expired() ? 0 : 1, focused ? 1 : 0,
                                            focused && focused->isEnabled() ? 1 : 0);
    if (focus && !relay.m_inputMethod.expired()) {
        relay.onKeyboardFocus(nullptr);
        relay.onKeyboardFocus(focus);
    }
    return state;
}

} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION()
{
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle)
{
    g_handle = handle;
    if (std::string(__hyprland_api_get_hash()) != std::string(__hyprland_api_get_client_hash())) {
        HyprlandAPI::addNotification(g_handle, "[mobarchy] built for another Hyprland: not loaded", CHyprColor{1.0, 0.2, 0.2, 1.0}, 5000);
        throw std::runtime_error("[mobarchy] version mismatch");
    }
    g_duration = makeShared<Config::Values::CIntValue>("plugin:mobarchy:turn_ms", "How long the screen takes to turn (ms)", 350);
    HyprlandAPI::addConfigValueV2(g_handle, g_duration);
    g_arriveMs = makeShared<Config::Values::CIntValue>("plugin:mobarchy:arrive_ms", "How long the picture takes to come forward on the panel that takes over (ms)", 320);
    HyprlandAPI::addConfigValueV2(g_handle, g_arriveMs);
    g_arriveHoldMs = makeShared<Config::Values::CIntValue>("plugin:mobarchy:arrive_hold_ms", "How long that panel is dark at least, from its first frame: it takes a while to come on (ms)", 250);
    HyprlandAPI::addConfigValueV2(g_handle, g_arriveHoldMs);

    g_holdMs = makeShared<Config::Values::CIntValue>("plugin:mobarchy:hold_ms", "How long a finger is held still on an app before the shell is told (ms)", 450);
    HyprlandAPI::addConfigValueV2(g_handle, g_holdMs);

    g_textInputCommand = HyprlandAPI::registerHyprCtlCommand(g_handle, SHyprCtlCommand{"mobarchy-textinput", true, textInputCommand});

    g_tick = makeShared<CEventLoopTimer>(std::nullopt, [](SP<CEventLoopTimer>, void*) { tick(); }, nullptr);
    g_pEventLoopManager->addTimer(g_tick);
    g_holdTimer = makeShared<CEventLoopTimer>(std::nullopt, [](SP<CEventLoopTimer>, void*) { held(); }, nullptr);
    g_pEventLoopManager->addTimer(g_holdTimer);

    g_listeners = {
        Event::bus()->m_events.config.preReload.listen([] { remember(); }),
        Event::bus()->m_events.monitor.layoutChanged.listen([] {
            g_layoutChanged = std::chrono::steady_clock::now();
            follow();
            compare();
        }),
        Event::bus()->m_events.config.reloaded.listen([] { compare(); }),
        Event::bus()->m_events.render.stage.listen([](eRenderStage s) { stage(s); }),
        Event::bus()->m_events.render.pre.listen([](PHLMONITOR m) { pre(m); }),
        Event::bus()->m_events.monitor.preCommit.listen([](PHLMONITOR m) { firstBuffer(m); }),
        PROTO::textInputV3->m_events.newTextInput.listen([](WP<CTextInputV3> ti) { textInputMade(ti); }),
        Event::bus()->m_events.input.keyboard.key.listen([](const IKeyboard::SKeyEvent& e, Event::SCallbackInfo&) {
            if (e.state == WL_KEYBOARD_KEY_STATE_PRESSED)
                mendTextInputs();
        }),
        Event::bus()->m_events.input.mouse.button.listen([](const IPointer::SButtonEvent&, Event::SCallbackInfo&) { mendTextInputs(); }),
        Event::bus()->m_events.window.open.listen([](PHLWINDOW) { mendTextInputs(); }),
        Event::bus()->m_events.window.active.listen([](PHLWINDOW, Desktop::eFocusReason) { mendTextInputs(); }),
        Event::bus()->m_events.input.touch.down.listen([](const ITouch::SDownEvent& e, Event::SCallbackInfo&) { touchDown(e); }),
        Event::bus()->m_events.input.touch.motion.listen([](const ITouch::SMotionEvent& e, Event::SCallbackInfo&) { touchMotion(e); }),
        Event::bus()->m_events.input.touch.up.listen([](const ITouch::SUpEvent& e, Event::SCallbackInfo&) { touchUp(e.touchID); }),
        Event::bus()->m_events.input.touch.cancel.listen([](const ITouch::SCancelEvent& e, Event::SCallbackInfo&) { touchUp(e.touchID); }),
        Event::bus()->m_events.monitor.removed.listen([](PHLMONITOR m) {
            if (m)
                g_lit.erase(m->m_name);
        }),
    };

    return {"mobarchy", "Mobarchy: the screen turns as the device does, and stays on what it showed", "Mobarchy", "0.1"};
}

APICALL EXPORT void PLUGIN_EXIT()
{
    // (the listeners go with the plugin: one left behind would call into its unloaded code)
    g_listeners.clear();
    if (g_textInputCommand)
        HyprlandAPI::unregisterHyprCtlCommand(g_handle, g_textInputCommand);
    g_textInputCommand.reset();
    g_pEventLoopManager->removeTimer(g_tick);
    g_tick.reset();
    g_pEventLoopManager->removeTimer(g_holdTimer);
    g_holdTimer.reset();
    g_hold.reset();
    g_heldId.reset();
    g_fingers.clear();
    g_turns.clear();
    g_arrivals.clear();
    g_shown.reset();
    g_shownLayers.clear();
    g_layersLast.clear();
    g_lit.clear();
    g_pHyprRenderer->m_directScanoutBlocked = false;
}
