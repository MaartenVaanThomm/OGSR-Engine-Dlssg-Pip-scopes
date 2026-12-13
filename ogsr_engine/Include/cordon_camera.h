// N0 preview PM diagnostic poses. GPT-6.3 Astra (Codex).
// Row vectors. Sequential float32 products and additions per DX12 e48720fbe.
// Fixed Cordon reference only. Never substitute these for the live actor camera.
#pragma once
namespace cordon_camera
{
struct Pose { const char* name; unsigned play; float vp[16]; };
inline constexpr Pose poses[] = {
    {"outdoor", 50, {
        -0.138439476f, -0.335105538f, -0.961035848f, -0.960635602f,
        3.44971021e-08f, 1.45753598f, -0.227095470f, -0.227000892f,
        0.830379307f, -0.0558683090f, -0.160222307f, -0.160155579f,
        100.527771f, -35.6042480f, -169.634079f, -169.363434f,
    }},
    {"doorway", 1760, {
        0.841835022f, 0.00452249404f, -0.00192052976f, -0.00191973220f,
        -0.00268842140f, 1.48956716f, -0.0968562588f, -0.0968160406f,
        0.00136221724f, 0.144903675f, 0.995713890f, 0.995300412f,
        143.202682f, 47.9119453f, 133.345169f, 133.489807f,
    }},
    {"indoor", 1900, {
        0.841840267f, 0.000104058185f, 0.000667375803f, 0.000667098677f,
        -1.21952644e-08f, 1.48854554f, -0.103686683f, -0.103643626f,
        -0.000564632704f, 0.155113593f, 0.995027423f, 0.994614244f,
        142.989334f, 48.2832718f, 131.894348f, 132.039581f,
    }},
};
}
