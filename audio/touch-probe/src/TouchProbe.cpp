#include "mpc_plugin.h"
#include "TouchMove.h"

#include <array>
#include <chrono>
#include <mutex>
#include <thread>

namespace {
enum Parameter { X, Y, PadDown, Hold, PickUp, Place, Cancel, ClearTrace,
                 Armed, Seam, LastPlacement, XYReadout, EdgeReadout, PlainSlider, ResetSlider, CardCell };

class TouchProbe final : public mpc::Plugin {
public:
    TouchProbe() : Plugin(pluginInfo())
    {
        integer("x", "Touch X", 100, 50);
        integer("y", "Touch Y", 100, 50);
        integer("pad_down", "Pad Mouse Down", 1);
        integer("hold", "Hold contact", 1);
        integer("pick_up", "Pick up branch", 1);
        integer("place", "Place explicitly", 1);
        integer("cancel", "Cancel preview", 1);
        integer("clear", "Clear trace", 1);
        integer("armed", "Branch armed", 1);
        integer("seam", "Preview seam", 3);
        integer("last", "Last placement", 3);
        integer("xy", "XY events", 1);
        integer("edges", "Edge events", 1);
        integer("plain_slider", "Plain slider", 100);
        integer("reset_slider", "Reset slider", 100);
        integer("card_cell", "Gain card cell", TouchMove::Columns * TouchMove::Rows - 1, move_.cardCell());
#if defined(__linux__) && defined(__arm__)
        try { traceThread_ = std::thread([this] { drainTrace(); }); }
        catch (...) { mpc::log("schema-touch-dnd trace thread unavailable"); }
#endif
    }

    ~TouchProbe() override
    {
        stopped_.store(true, std::memory_order_relaxed);
        if (traceThread_.joinable()) traceThread_.join();
    }

    void process(mpc::ProcessContext& context) override
    {
        for (int channel = 0; channel < context.numOutputs; ++channel) {
            auto* output = context.outputs[channel];
            const auto* input = context.inputs && channel < context.numInputs ? context.inputs[channel] : nullptr;
            if (!output || output == input) continue;
            if (input) std::copy_n(input, context.numFrames, output);
            else std::fill_n(output, context.numFrames, 0.f);
        }
    }

    void parameterChanged(int index, float value) override
    {
        if (index > ClearTrace && index != PlainSlider && index != ResetSlider) return;
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (publishing_) return;
        if (index == PlainSlider || index == ResetSlider) {
            record(index, static_cast<int>(value));
            return;
        }
        if (index >= PickUp && value < 0.5f) return;
        const int sample = static_cast<int>(value);
        if (index == ClearTrace) {
            xEvents_ = yEvents_ = padEvents_ = holdEvents_ = 0;
            move_.reset();
        }
        if (index == X || index == Y) {
            (index == X ? xEvents_ : yEvents_)++;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started_).count();
            move_.dragTo(getInt(X), getInt(Y), ms);
        }
        if (index == PadDown) {
            ++padEvents_;
            move_.beginDrag(getInt(X), getInt(Y));
        }
        if (index == Hold) ++holdEvents_;
        if (index == PickUp) move_.arm();
        if (index == Place) move_.place();
        if (index == Cancel) move_.cancel();
        record(index, sample);
        publishing_ = true;
        if (index >= PickUp) publish(index, 0);
        publish(Armed, move_.armed);
        publish(Seam, move_.target);
        publish(LastPlacement, move_.placed);
        publish(CardCell, move_.cardCell());
        if (index <= Hold || index == ClearTrace) {
            notifyHostParameterChanged(XYReadout);
            notifyHostParameterChanged(EdgeReadout);
        }
        requestDisplayUpdate();
        publishing_ = false;
    }

    bool formatValue(int index, float, std::string& text) override
    {
        if (index != XYReadout && index != EdgeReadout && index != LastPlacement) return false;
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (index == XYReadout) {
            text = "X " + std::to_string(getInt(X)) + "  Y " + std::to_string(getInt(Y)) +
                   "  (" + std::to_string(xEvents_) + " / " + std::to_string(yEvents_) + " events)";
        } else if (index == EdgeReadout) {
            text = "Down " + std::to_string(padEvents_) + "  Hold " + std::to_string(getInt(Hold)) +
                   "  (" + std::to_string(holdEvents_) + " changes)";
        } else {
            text = move_.placed ? "Placed at seam " + std::to_string(move_.placed) : "Nothing placed";
        }
        return true;
    }

    void loadExtraState(const uint8_t*, size_t) override
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        move_.reset();
        xEvents_ = yEvents_ = padEvents_ = holdEvents_ = 0;
        publishing_ = true;
        for (int i = PadDown; i <= LastPlacement; ++i) publish(i, 0);
        publish(CardCell, move_.cardCell());
        publishing_ = false;
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Event { int64_t ms; unsigned sequence; int index, value, x, y, seam; };

    void record(int index, int value)
    {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started_).count();
        events_[written_ % events_.size()] = {ms, written_, index, value, getInt(X), getInt(Y), move_.target};
        ++written_;
    }

    void drainTrace()
    {
        for (;;) {
            unsigned count = 0;
            std::array<Event, 128> pending{};
            {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                if (written_ - read_ > events_.size()) read_ = written_ - static_cast<unsigned>(events_.size());
                while (read_ < written_) pending[count++] = events_[read_++ % events_.size()];
            }
            constexpr const char* names[] = {"x", "y", "pad-down", "hold", "pick-up", "place", "cancel", "clear"};
            for (unsigned i = 0; i < count; ++i) {
                const auto& e = pending[i];
                const char* name = e.index == PlainSlider ? "slider" : e.index == ResetSlider ? "reset-slider" : names[e.index];
                mpc::log("schema-touch-dnd %u %lld %s=%d x=%d y=%d seam=%d", e.sequence,
                         static_cast<long long>(e.ms), name, e.value, e.x, e.y, e.seam);
            }
            if (stopped_.load(std::memory_order_relaxed)) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    }

    void integer(const char* id, const char* name, int max, int initial = 0)
    {
        auto parameter = mpc::intParam(id, name, 0, max, initial);
        parameter.automatable = false;
        addParam(parameter);
    }

    void publish(int index, int value)
    {
        if (getInt(index) == value) return;
        set(index, static_cast<float>(value));
        notifyHostParameterChanged(index);
    }

    static mpc::PluginInfo pluginInfo()
    {
        mpc::PluginInfo info;
        info.name = "Schema Touch Probe";
        info.vendor = "Schema Lab";
        info.uniqueId = MPC_FOURCC('S','c','T','d');
        info.version = 103;
        info.numInputs = 2;
        info.numOutputs = 2;
        return info;
    }

    TouchMove move_;
    const Clock::time_point started_ = Clock::now();
    std::recursive_mutex mutex_;
    bool publishing_ = false;
    unsigned xEvents_ = 0, yEvents_ = 0, padEvents_ = 0, holdEvents_ = 0;
    std::array<Event, 128> events_{};
    unsigned written_ = 0, read_ = 0;
    std::atomic<bool> stopped_{false};
    std::thread traceThread_;
};
}

MPC_PLUGIN_ENTRY(TouchProbe)
