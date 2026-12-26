-- The finished frame to HDR10, see docs/HDR.md
function element_0(shader, t_base, t_second, t_detail)
	shader:begin("stub_screen_space", "hdr_output")
		:fog(false)
		:zb(false, false)
	shader:dx10texture("s_image", "$user$base_0")
end
