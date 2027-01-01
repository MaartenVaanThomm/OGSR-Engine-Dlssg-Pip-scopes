@echo off
rem OGSR N7 interactive preview launcher by GPT-6.3 Astra (Codex)
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
for %%F in (fsgame.ltx bin_x64\xrEngine-N7.exe bin_x64\OpenAL32.dll bin_x64\nvngx_dlss.dll bin_x64\nvngx_dlssg.dll _appdata_\user_ogsr.ltx _appdata_\savedgames\test.sav) do (
    if not exist "%%F" (
        echo Missing %%F
        echo See N7-README.txt for setup in a separate OGSR GA game copy.
        goto failed
    )
)
set "cfg=_appdata_\n7_interactive.ltx"
if not exist "%cfg%" (
    copy /b "_appdata_\user_ogsr.ltx" "%cfg%" >nul || goto failed
    (
        echo(
        echo rs_fullscreen off
        echo r_aa_mode st_opt_taa
        echo r_dlssg off
        echo r2_ssao st_opt_off
        echo r2_sun_quality st_opt_low
        echo r2_sun_details off
        echo r2_light_details off
        echo r2_detail_bump on
        echo r2_volumetric_lights off
        echo r2_sun_depth_near_scale 1.
        echo r2_sun_depth_far_scale 1.
        echo r2_ls_depth_scale 1.00001
        echo r2_ls_depth_bias -0.00005
        echo r__smap_cascade0_size 2048x2048
        echo r__smap_cascade2_size 1024x1024
        echo r__smap_lights_size 3072x3072
        echo r_smap_2side on
        echo r_smap_lights_2side off
        echo ssfx_shadows_enable off
        echo ssfx_sss_enable off
        echo ssfx_shadow_cascades ^(25, 60, 160^)
        echo ssfx_shadows ^(1024, 1536, 0^)
        echo r_3dss_pip_share_sun 0
        echo r_3dss_pip_details 1
        echo r_3dss_pip_res_scale 1.
        echo r_3dss_pip_smaa 0
        echo bind_console quit kF10
    ) >>"%cfg%" || goto failed
)
cd bin_x64 || goto failed
echo N7 interactive Cordon preview. F10 quits without saving.
.\xrEngine-N7.exe -ltx n7_interactive.ltx -nodlssg -r5_native -n7_interactive -level_live -level_live_no_import -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui -start server(test/single/alife/load) client(localhost)
if errorlevel 1 goto failed
popd
exit /b 0

:failed
echo N7 did not start or closed with an error. Check _appdata_\logs.
popd
pause
exit /b 1
