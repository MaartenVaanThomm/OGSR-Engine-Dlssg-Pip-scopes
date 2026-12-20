#pragma once

#include <algorithm>
#include <cmath>

// Dynamika animacji HUD. Pozycje w bazie ramion, jednostki silnika i sekundy.
// Dwa punkty podparcia w aktualnej pozie HUD i jedna sztywna transformacja.
namespace romeohands
{
struct Vec
{
    float x{}, y{}, z{};
    Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec operator*(float f) const { return {x*f, y*f, z*f}; }
    float Dot(Vec b) const { return x*b.x + y*b.y + z*b.z; }
    Vec Cross(Vec b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
    float Size() const { return std::sqrt(Dot(*this)); }
    Vec Limit(float radius) const
    {
        const float n = Size();
        return n > radius ? (*this)*(radius/n) : *this;
    }
};

// Wektor obrotu daje jedna ortogonalna transformacje, bez skalowania obu ramion.
inline Vec Rotate(Vec r, Vec v)
{
    const float a = r.Size();
    const float s = a < .001f ? 1.f-a*a/6.f : std::sin(a)/a;
    const float c = a < .001f ? .5f-a*a/24.f : (1.f-std::cos(a))/(a*a);
    const Vec u = r.Cross(v);
    return v + u*s + r.Cross(u)*c;
}

struct Grip
{
    Vec right, left;
    bool paired{};
    Vec Centre() const { return paired ? right + (left-right)*.42f : right; }
};

struct Pose
{
    Vec pivot, travel, angle;
    Vec Place(Vec point) const { return pivot + travel + Rotate(angle, point-pivot); }
};

// Dokladny krok tlumienia krytycznego przy stalym wymuszeniu w tej klatce.
struct Spring
{
    Vec value{}, velocity{};
    void Step(float dt, float omega, Vec goal)
    {
        const Vec offset = value-goal;
        const Vec rate = velocity+offset*omega;
        const float decay = std::exp(-omega*dt);
        value = goal+(offset+rate*dt)*decay;
        velocity = (velocity-rate*(omega*dt))*decay;
    }
};

// Ruch obu dloni wzgledem oka. velocity jest predkoscia unoszenia
// niezalezna od biezacego obrotu widoku. W nieruchomym widoku jest to
// predkosc swobodnego powrotu. Zmiana predkosci kamery zmienia jedynie
// predkosc wzgledna, bez przestawiania modelu i bez wykrywania progu stopu.
struct Suspended
{
    Vec offset{}, velocity{};

    void Step(float dt, float omega, float damping, Vec frameSpeed)
    {
        if (!(dt > 0.f))
            return;
        // Dokladne rozwiazanie dla stalej predkosci bazy w przedziale dt.
        const float drag = damping*omega;
        const float wd = omega*std::sqrt(1.f-damping*damping);
        const float decay = std::exp(-drag*dt);
        const float c = std::cos(wd*dt)*decay;
        const float s = std::sin(wd*dt)*decay/wd;
        const Vec relative = velocity+frameSpeed;
        velocity = relative*(c-drag*s)-offset*(omega*omega*s)-frameSpeed;
        offset = offset*(c+drag*s)+relative*s;
    }
};

// Krótka odpowiedź na zmianę prędkości samej myszy. Stała rotacja nie
// wprowadza dodatkowego stałego wychylenia. Bez filtrowania kamery.
struct Brake
{
    Suspended swing{};

    void Step(float dt, float mass, float yawRate, float pitchRate)
    {
        const float load = std::sqrt((std::clamp)(mass,1.5f,7.f)/3.5f);
        const Vec input{yawRate,-pitchRate,0.f};
        const Vec speed = input*(1.f/std::sqrt(1.f+input.Dot(input)/4.f));
        swing.Step(dt,29.f/load,.52f,speed);
    }

    Vec Shift() const
    {
        const Vec v = swing.offset;
        return Vec{.135f*v.x,.110f*v.y,.035f*v.y}.Limit(.006f);
    }

    Vec Turn() const
    {
        const Vec v = swing.offset;
        return Vec{.16f*v.y,-.16f*v.x,-.75f*v.x}.Limit(.035f);
    }

    float Blur() const { return (std::min)(1.f,swing.offset.Size()*55.f); }
};

struct Carry
{
    Suspended travel{}, bank{};

    void Step(float dt, float load, float yaw, float pitch)
    {
        // Katowe predkosci FirstEye w rad/s, wspolna miekkosc dla skosow.
        // Pion porusza chwyt po luku w glab, poziom przechyla obie dlonie.
        const float scale = 1.f/std::sqrt(1.f+(yaw*yaw+pitch*pitch)/(1.8f*1.8f));
        const Vec speed{.21f*yaw,-.16f*pitch,.035f*yaw-.075f*pitch};
        travel.Step(dt,16.f/load,.62f,speed*scale);
        bank.Step(dt,19.f/load,.60f,{0.f,0.f,-.83f*yaw*scale});
    }

    Vec Shift() const { return travel.offset.Limit(.014f); }
    Vec Roll() const { return bank.offset.Limit(.052f); }
};

// Tryb 1 zachowuje szybki poczatek obrotu z #368. Tryb 2 izoluje
// prowadzenie z bazy. W trybie 0 pozostaje pelna odpowiedz #368.
inline float PanLeadShare(int mode)
{
    return mode == 1 ? .18f : (mode == 2 ? 0.f : 1.f);
}

struct Drive
{
    Vec right{}, left{}; // niezalezne przemieszczenia barkow
    float yawRate{}, pitchRate{}, mass{3.5f};
    Vec pulse{}, twist{};
    bool momentum{true};
    float turnShare{1.f};
};

struct Rig
{
    Spring linear{}, angular{};
    Carry carry{};

    // Ruch wspolny obu punktow przesuwa srodek. Roznica poprzeczna
    // obraca model wokol srodka chwytu. Skladowa wzdluz osi nie rozciaga rak.
    void Step(float dt, const Grip& grip, const Drive& in)
    {
        if (!(dt > 0.f))
            return;
        const Vec bar = grip.left-grip.right;
        const float span = bar.Size();
        const bool pair = grip.paired && span > .04f;
        const float load = std::sqrt((std::clamp)(in.mass,1.5f,7.f)/3.5f);
        Vec centre = in.right, torque{};
        if (pair)
        {
            centre = in.right+(in.left-in.right)*.42f;
            torque = bar.Cross(in.left-in.right)*(1.f/(span*span));
        }

        // Predkosc pierwszej kamery wprowadza przeciwne odchylenia w obu
        // punktach. Uklad nadal reaguje przy nieruchomym szkielecie aktora.
        // Miekka kompresja dotyczy tylko animacji. Nie ogranicza ruchu widoku.
        const Vec sweep{in.yawRate,-in.pitchRate,0.f};
        const Vec axis = pair ? bar*(1.f/span) : Vec{0.f,0.f,1.f};
        const float lever = pair ? (std::clamp)(span,.16f,.45f) : .27f;
        const Vec quick = axis.Cross(sweep)*(-.014f*load/lever);
        // Udzial liczymy po ograniczeniu skladowej, zeby szybki obrot
        // nie odzyskal pelnej amplitudy kosztem ruchu bazowego.
        const float k = in.turnShare;
        const float atten = k/std::sqrt(1.f+(1.f-k*k)*quick.Dot(quick)/(.080f*.080f));
        torque = torque + quick*atten;
        const Vec turn = torque*(1.f/std::sqrt(1.f+torque.Dot(torque)/(.080f*.080f)));
        const Vec shift = centre*(1.f/std::sqrt(1.f+centre.Dot(centre)/(.018f*.018f)));
        // Wyprzedzenie przodu i przesuwanie srodka sa rownolegle.
        // Nie filtrujemy kamery ani nie zasilamy pedu wyjsciem obrotu.
        if (in.momentum)
            carry.Step(dt,load,in.yawRate,in.pitchRate);
        else
            carry = Carry{};
        linear.Step(dt,52.f/load,shift+in.pulse);
        angular.Step(dt,42.f/load,turn+in.twist);
    }

    Pose Result(const Grip& grip, float amount) const
    {
        return {grip.Centre(),(linear.value+carry.Shift())*amount,(angular.value+carry.Roll())*amount};
    }
};
} // namespace romeohands
