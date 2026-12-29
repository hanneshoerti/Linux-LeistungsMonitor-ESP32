#pragma once
#include <stdint.h>

// Vier Stellen sind schnell durchprobiert. Nach fünf Fehlern ist die Anmeldung
// eine Minute gesperrt, danach bei jedem weiteren Fehler doppelt so lange, höchstens 16 Minuten.
struct LoginGuard {
  uint8_t fails = 0;
  uint32_t since = 0, lock_ms = 0;

  bool locked(uint32_t now) const { return lock_ms && now - since < lock_ms; }
  void fail(uint32_t now) {
    if (fails < 9) fails++;
    if (fails >= 5) {
      since = now;
      lock_ms = 60000UL << (fails - 5);
    }
  }
  void success() { *this = LoginGuard(); }
};
