-- [PiP glass] The scope image at half size, then blurred across and down (CRenderTarget::phase_pip_glass_filter).
-- shaders/r3/pip_glass.h reads the result as s_pip_glass.
function element_0(shader, t_base, t_second, t_detail)
    shader:begin("stub_screen_space", "pip_glass_down")
        :fog(false)
        :zb(false, false)
    shader:dx10texture("s_prev_frame", "$user$generic_combine_scope")
    shader:dx10sampler("smp_rtlinear")
end

function element_1(shader, t_base, t_second, t_detail)
    shader:begin("stub_screen_space", "pip_glass_blur")
        :fog(false)
        :zb(false, false)
    shader:dx10texture("s_image", "$user$pip_glass_a")
    shader:dx10sampler("smp_rtlinear")
end

function element_2(shader, t_base, t_second, t_detail)
    shader:begin("stub_screen_space", "pip_glass_blur")
        :fog(false)
        :zb(false, false)
    shader:dx10texture("s_image", "$user$pip_glass_b")
    shader:dx10sampler("smp_rtlinear")
end
