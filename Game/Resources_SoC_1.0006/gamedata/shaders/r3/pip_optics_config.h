#ifndef PIP_OPTICS_CONFIG_H
#define PIP_OPTICS_CONFIG_H

#define PIP_GLASS_START 0.56          // od jakiego promienia (0..1) zaczyna sie zagiecie szkla (srodek pozostaje 100% plaski)
#define PIP_GLASS_BEND 0.38           // sila zagiecia i zawiniecia krawedzi (fold-over: 0.25 delikatnie, 0.38 mocno i szklano)
#define PIP_GLASS_DISPERSION 0.14     // rozszczepienie RGB (aberracja na grubym szkle)
#define PIP_GLASS_SOFTNESS 0.004      // lekkie zmiekczenie styczne w strefie zawiniecia szkla
#define PIP_GLASS_TAPS 33             // liczba probek spektralnych (gladsze przejscie kolorow)
#define PIP_TUBE_REFL_STRENGTH 2.4   // sila dynamicznych odbic na sciance tubusa (anomalia / ogien / niebo)
#define PIP_TUBE_RIM_CRISP 1.75       // ostrosc swiecacego luku przy samej krawedzi okularu
#define PIP_GLASS_EDGE_DARK 0.26      // przyciemnienie samego zalamania grubego szkla na krawedzi


#define PIP_MIRROR_START 0.82           // od jakiego promienia (0..1) zaczyna sie lustrzany pas krawedzi (0.78 szerzej .. 0.88 wezej)
#define PIP_MIRROR_POWER 1.48           // krzywizna odbicia cylindrycznego (1.2 plycej .. 1.8 mocniejsze zagiecie do krawedzi)
#define PIP_MIRROR_ROUGH_TANG 0.032     // satynowe rozciagniecie odbicia wzdluz obwodu tubusa (0.02 ostrzej .. 0.08 miekszy luk)
#define PIP_MIRROR_ROUGH_RAD 0.028      // delikatna miekkosc promieniowa odbicia (0.02 ostra wstega .. 0.08 bardziej rozmyte)
#define PIP_MIRROR_BAFFLE_FALLOFF 0.6  // tlumienie swiatla ze srodka przez wyczernienie tubusa (wyzsze = silniejsze tylko przy brzegu)


#define PIP_SUSAT_FUNNEL_WIDTH 0.03     // szerokosc ciemnego lejka 3D wewnatrz rimu SUSAT (0.14 smukly .. 0.25 gleboki; 0 = wyl.)
#define PIP_SUSAT_FUNNEL_DEPTH 0.64     // glebokosc 3D stozka lejka i sila paralaksy (0.25 plycej .. 0.65 glebiej)
#define PIP_SUSAT_FUNNEL_BAFFLES 0   // wyrazistosc koncentrycznych pierscieni antyodblaskowych wewnatrz lejka (0..1)
#define PIP_SUSAT_FUNNEL_SPILL 0.35     // subtelny odblask swiatla z wnetrza soczewki na sciance lejka przy szkle (0..0.35)


#define PIP_PSO_FUNNEL_WIDTH 0.09       // szerokosc ciemnego lejka 3D wewnatrz gumy PSO (0.14 smukly .. 0.24 gleboki; 0 = wyl.)
#define PIP_PSO_FUNNEL_DEPTH 0.46       // glebokosc 3D stozka lejka PSO i sila paralaksy (0.25 plycej .. 0.65 glebiej)
#define PIP_PSO_FUNNEL_BAFFLES 0        // wyrazistosc koncentrycznych pierscieni antyodblaskowych wewnatrz PSO (0..1)
#define PIP_PSO_FUNNEL_SPILL 0.18       // subtelny odblask swiatla z wnetrza soczewki na sciance lejka PSO (0..0.35)

// Cien zrenicy wyjsciowej PSO i SUSAT (r_3dss_pip_pupil > 0); ksztalt cienia ustawia sie w konsoli (r_3dss_pip_pupil_*)
#define PIP_PUPIL_WALL_LIGHT 0.10       // jak bardzo guma muszli podswietla ciemne wnetrze lunety za krawedzia zrenicy (0 = czysta czern)

#endif
