-- Night vision of helmets, docs/NIGHT_VISION.md

-- the light of the device, at the resolution of the scene
function element_0(shader, t_base, t_second, t_detail)
	shader:begin("stub_screen_space", "helmet_nv_light")
		:fog(false)
		:zb(false, false)
	shader:dx10texture("s_image", "$user$generic0")
	shader:dx10texture("s_position", "$user$position")
	shader:dx10texture("s_diffuse", "$user$albedo")

	shader:dx10sampler("smp_nofilter")
	shader:dx10sampler("smp_rtlinear")
end

-- its picture
function element_1(shader, t_base, t_second, t_detail)
	shader:begin("stub_screen_space", "helmet_nv")
		:fog(false)
		:zb(false, false)
	shader:dx10texture("s_image", "$user$postprocess0")
	shader:dx10texture("s_position", "$user$position")
	shader:dx10texture("s_zbuffer", "$user$zbuffer")
	shader:dx10texture("s_blur_8", "$user$blur_8")
	shader:dx10texture("s_glass_edge", "shaders\\helmet_glass")

	shader:dx10sampler("smp_nofilter")
	shader:dx10sampler("smp_rtlinear")
end
