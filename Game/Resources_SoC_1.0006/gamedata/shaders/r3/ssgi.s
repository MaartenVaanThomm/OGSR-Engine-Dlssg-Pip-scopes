local function pass(shader, ps)
	shader:begin("stub_screen_space", ps)
		:fog(false)
		:zb(false, false)
end

local function samplers(shader)
	shader:dx10sampler("smp_nofilter")
	shader:dx10sampler("smp_rtlinear")
end

-- Position at half resolution
function element_0(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_pos")
	shader:dx10texture("s_position", "$user$position")
	shader:dx10texture("s_zbuffer", "$user$zbuffer")
	shader:dx10texture("s_heat", "$user$heat")
end

-- Rays
function element_1(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_trace")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_color", "$user$ssgi_color")
	shader:dx10texture("s_velocity", "$user$velocity")
	shader:dx10texture("s_bluenoise", "fx\\blue_noise")
	samplers(shader)
end

-- Previous frames
function element_2(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_accum")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_temp", "$user$ssgi_temp")
	shader:dx10texture("s_ssgi_history", "$user$ssgi_history")
	shader:dx10texture("s_ssgi_prev_pos", "$user$ssgi_prev_pos")
	shader:dx10texture("s_velocity", "$user$velocity")
	samplers(shader)
end

-- Blur, there and back (also of the view through the scope)
function element_3(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_blur")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_temp", "$user$ssgi")
end

function element_4(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_blur")
	shader:dx10texture("s_ssgi_pos", "$user$ssgi_pos")
	shader:dx10texture("s_ssgi_temp", "$user$ssgi_temp")
end

-- After combine_1: lit scene at half resolution for the rays of the next frame
function element_5(shader, t_base, t_second, t_detail)
	pass(shader, "ssgi_color")
	shader:dx10texture("s_image", "$user$generic_temp")
end
