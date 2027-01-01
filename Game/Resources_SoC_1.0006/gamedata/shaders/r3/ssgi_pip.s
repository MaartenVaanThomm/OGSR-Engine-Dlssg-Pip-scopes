-- Rays and previous frames for the view through the scope, the rest is in ssgi.s
local function pass(shader, ps)
	shader:begin("stub_screen_space", ps)
		:fog(false)
		:zb(false, false)
end

local function samplers(shader)
	shader:dx10sampler("smp_nofilter")
	shader:dx10sampler("smp_rtlinear")
end

-- Rays
function element_0(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_trace_pip")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_color", "$user$ssgi_color_pip")
	shader:dx10texture("s_bluenoise", "fx\\blue_noise")
	samplers(shader)
end

-- Previous frames
function element_1(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_accum_pip")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_temp", "$user$ssgi_temp")
	shader:dx10texture("s_ssgi_history", "$user$ssgi_history_pip")
	shader:dx10texture("s_ssgi_prev_pos", "$user$ssgi_prev_pos_pip")
	samplers(shader)
end
