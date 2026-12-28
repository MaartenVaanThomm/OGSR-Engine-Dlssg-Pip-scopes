function element_0(shader, t_base, t_second, t_detail)
	shader:begin("stub_screen_space", "helmet_glass")
		:fog(false)
		:zb(false, false)
	shader:dx10texture("s_image", "$user$postprocess0")
	shader:dx10texture("s_blur_8", "$user$blur_8")
	shader:dx10texture("s_glass_edge", "shaders\\helmet_glass")

	shader:dx10sampler("smp_nofilter")
	shader:dx10sampler("smp_rtlinear")
end
