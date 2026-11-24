#include "HUB75_84x84/hub75.h"
#include "host_obs.h"

extern "C" void __real__ZN5HUB755clearEv(HUB75 * self);
extern "C" void __real__ZN5HUB7513drawFullWidthEPKc5Colorib(HUB75 * self, const char * text, Color c, int scale, bool large);
extern "C" void __real__ZN5HUB759draw_textEiiPKc5Colori(HUB75 * self, int x, int y, const char * text, Color c, int scale);

extern "C" void __wrap__ZN5HUB755clearEv(HUB75 * self) {
    test_note_display_mutation();
    __real__ZN5HUB755clearEv(self);
}

extern "C" void __wrap__ZN5HUB7513drawFullWidthEPKc5Colorib(HUB75 * self, const char * text, Color c, int scale, bool large) {
    test_note_display_mutation();
    __real__ZN5HUB7513drawFullWidthEPKc5Colorib(self, text, c, scale, large);
}

extern "C" void __wrap__ZN5HUB759draw_textEiiPKc5Colori(HUB75 * self, int x, int y, const char * text, Color c, int scale) {
    test_note_display_mutation();
    __real__ZN5HUB759draw_textEiiPKc5Colori(self, x, y, text, c, scale);
}
