#pragma once

struct firedeps
{
    Fmatrix m_FireParticlesXForm; //направление для партиклов огня и дыма
    Fvector vLastFP{}; // fire point
    Fvector vLastFP2{}; // fire point2
    Fvector vLastFD{}; // fire direction
    Fvector vLastSP{}; // shell point
    Fvector vLastShootPoint{}; // shoot point
    // B1: ballistic ray without the ImmersionMotion sway (screen-centre with hard crosshair).
    // Follows vLastShootPoint/vLastFD unless setup_firedeps recovers the clean pair from the sway.
    Fvector vShotPoint{};
    Fvector vShotFD{};
    // True only when the clean pair was actually recovered from W^-1 (starts false every call).
    bool bShotClean{};

    firedeps() { m_FireParticlesXForm.identity(); }
};
