#pragma once

#include "../xrRender/r_sun_cascades.h"
#include "../xrRender/Light_DB.h"
#include "r4_cpu.h"
#include "r4_sun.h"

r4sun::Tick r4sunTick();
void r4sunComplete(r4sun::View* view);
r4sun::View* r4sunBegin(unsigned frame, bool pip, bool active);

// TODO: move it into separate file.
struct i_render_phase
{
    explicit i_render_phase(const xr_string& name_in) : name(name_in)
    {
        o.active = false;
        o.mt_calc_enabled = false;
        o.mt_draw_enabled = false;
    }

    virtual ~i_render_phase() = default;

    ICF void run(r4sun::View* capture = nullptr)
    {
        if (!o.active)
            return;

        sun_capture = capture;
        auto main = [this] {
            if (sun_capture && o.mt_calc_enabled) sun_capture->calc_begin = r4sunTick();
            calculate();
            if (sun_capture) sun_capture->calc_end = r4sunTick();

            if (o.mt_draw_enabled)
            {
                if (sun_capture) sun_capture->draw_enqueue = r4sunTick();
                draw_task = TTAPI->submit([this] {
                    if (sun_capture) sun_capture->draw_begin = r4sunTick();
                    render();
                    if (sun_capture) sun_capture->draw_end = r4sunTick();
                });
                draw_task_started = true;
            }
        };

        if (sun_capture) sun_capture->calc_enqueue = r4sunTick();
        if (o.mt_calc_enabled)
        {
            main_task = TTAPI->submit(main);
            main_task_started = true;
        }
        else
        {
            if (sun_capture) sun_capture->calc_begin = sun_capture->calc_enqueue;
            main();
        }
    }

    ICF void sync()
    {
        if (sun_capture) sun_capture->sync_begin = r4sunTick();
        // Main-thread elapsed time only; worker execution is not measured.
        // The collector ignores these generic sync calls outside SunSync.
        if (main_task_started)
        {
            r4cpu::detailStart(r4cpu::Detail::CalcWait);
            main_task.wait();
            r4cpu::detailStop(r4cpu::Detail::CalcWait);
            main_task_started = false;
        }

        if (draw_task_started)
        {
            r4cpu::detailStart(r4cpu::Detail::DrawWait);
            draw_task.wait();
            r4cpu::detailStop(r4cpu::Detail::DrawWait);
            draw_task_started = false;
        }
        else
        {
            r4cpu::detailStart(r4cpu::Detail::Inline);
            if (sun_capture) sun_capture->draw_enqueue = sun_capture->draw_begin = r4sunTick();
            render();
            if (sun_capture) sun_capture->draw_end = r4sunTick();
            r4cpu::detailStop(r4cpu::Detail::Inline);
        }

        if (sun_capture) sun_capture->ready = sun_capture->flush_begin = r4sunTick();
        r4cpu::detailStart(r4cpu::Detail::Flush);
        flush();
        if (sun_capture) { sun_capture->flush_end = r4sunTick(); r4sunComplete(sun_capture); sun_capture = nullptr; }
        r4cpu::detailStop(r4cpu::Detail::Flush);

        o.active = false;
    }

    virtual void init() = 0;
    virtual void calculate() = 0;
    virtual void render() = 0;
    virtual void flush() {}

    struct options_t
    {
        bool active;
        bool mt_calc_enabled;
        bool mt_draw_enabled;
    } o;

    r4sun::View* sun_capture{};
    std::future<void> main_task;
    bool main_task_started{};
    std::future<void> draw_task;
    bool draw_task_started{};

    xr_string name{"<UNKNOWN>"};
};

struct render_rain : public i_render_phase
{
    render_rain() : i_render_phase("rain_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;

    void apply_only(CBackend& cmd_list);

    light RainLight;
    u32 context_id{CHW::INVALID_CONTEXT_ID};
    bool last_active{};
};

struct render_sun : public i_render_phase
{
    render_sun() : i_render_phase("sun_render") {}

    void init() override;
    void calculate() override;
    void render() override;
    void flush() override;

    void accumulate_cascade(u32 cascade_ind);
    void accumulate_only(CBackend& cmd_list);
    bool last_active{};

    sun::cascade m_sun_cascades[R__NUM_SUN_CASCADES]{};
    light* sun{nullptr};
    bool need_to_render_sunshafts{false};
    bool last_cascade_chain_mode{false};

    u32 contexts_ids[R__NUM_SUN_CASCADES]{};
    CBackend::_stats stats[R__NUM_SUN_CASCADES]{};

    task_thread_pool::task_thread_pool sun_cascade_pool{"MT_SUN", R__NUM_SUN_CASCADES};
};