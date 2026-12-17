// Reloj de la tinta temporal. Cuenta desde el final del último trazo temporal, para que un dibujo
// de varios trazos desaparezca junto. Los tiempos se pasan en segundos (reloj simulable).
#pragma once

namespace core {

class InkFade {
public:
    enum class Phase { Idle, Drawing, Waiting, Fading, Done };

    void Configure(double holdSec, double fadeSec);
    void StrokeStarted();          // mientras se dibuja no corre el reloj
    void StrokeEnded(double now);  // reinicia la cuenta
    void Reset();                  // ya no queda tinta temporal

    Phase At(double now) const;
    double Opacity(double now) const;      // 1 mientras espera; baja a 0 al fundirse
    double NextEventIn(double now) const;  // segundos hasta el siguiente cambio de fase; < 0 si no hay
    double FadeSeconds() const { return fade_; }
    double HoldSeconds() const { return hold_; }

private:
    double hold_ = 2.5, fade_ = 0.6;
    double lastEnd_ = 0;
    bool active_ = false, drawing_ = false;
};

}  // namespace core
