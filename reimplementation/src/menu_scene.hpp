#pragma once

#include "input_script.hpp"
#include "native_options.hpp"
#include <chrono>

namespace swiv3d::host {

class MenuScene {
    using Clock = std::chrono::steady_clock;
public:
    void open(detail::MissionSession& session, bool home) {
        next_ = Clock::now();
        before_.reset();
        frame_ = {};
        if (home) {
            session.mission->reload_background();
        } else if (session.mission && !session.cutscene &&
                   session.frontend->state().phase == FrontendPhase::mission_request) {
            RenderTiming preview;
            preview.pass = RenderPass::preview;
            preview.overlays = OverlayMode::none;
            frame_ = session.mission->render(session.globals, preview);
        }
    }

    const MissionFrame& still() const { return frame_; }

    const MissionFrame& demo(detail::MissionSession& session, const NativeOptions& options, Clock::time_point now) {
        constexpr auto step = std::chrono::microseconds(1000000 / mission_tick_rate);
        RenderTiming timing;
        timing.overlays = OverlayMode::none;
        timing.asset_pack = session.asset_pack;
        timing.presentation = options.presentation;
        if (now >= next_) {
            // Discard time spent switching displays, loading previews or away from the window.
            if (now > next_ + step) { next_ = now; }
            next_ += step;
            if (frame_.pixels.empty() || options.presentation.camera_motion != 0) {
                if (!before_) { before_ = std::make_unique<MissionState>(); }
                *before_ = session.mission->state();
                detail::advance_session(session, {});
                frame_ = session.mission->render(session.globals, timing);
                session.mission->take_sound_events();
            }
        }
        if (options.motion == MotionMode::smooth && before_ && options.presentation.camera_motion != 0) {
            timing.pass = RenderPass::preview;
            timing.previous_state = before_.get();
            timing.interpolation = 1.0 - std::chrono::duration<double>(next_ - now) / step;
            frame_ = session.mission->render(session.globals, timing);
        }
        return frame_;
    }

private:
    Clock::time_point next_{};
    MissionFrame frame_;
    std::unique_ptr<MissionState> before_;
};

}
