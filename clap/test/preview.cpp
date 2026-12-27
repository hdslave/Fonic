// Renders the plug-in screen to a BMP so the layout can be checked without the unit.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" const clap_plugin_entry_t clap_entry;

int main(int argc, char** argv)
{
    const char* out = argc > 1 ? argv[1] : "screen.bmp";
    clap_entry.init("");
    const clap_plugin_factory_t* f = (const clap_plugin_factory_t*) clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID);
    const clap_plugin_descriptor_t* d = f->get_plugin_descriptor(f, 0);
    const clap_host_t host = {CLAP_VERSION_INIT, nullptr, "preview", "test", "", "0",
                              [](const clap_host_t*, const char*) -> const void* { return nullptr; },
                              [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};
    const clap_plugin_t* p = f->create_plugin(f, &host, d->id);
    p->init(p);
    p->activate(p, 44100, 1, 1024);
    const sixteen_plugin_screen_t* scr = (const sixteen_plugin_screen_t*) p->get_extension(p, "org.sixteen.screen/2");
    if (! scr)
    {
        std::printf("no screen extension\n");
        return 1;
    }
    scr->on_open(p, 780, 285);
    auto tap = [&](int x, int y) {
        scr->touch(p, SIXTEEN_TOUCH_DOWN, x, y);
        scr->touch(p, SIXTEEN_TOUCH_UP, x, y);
    };
    if (argc > 2 && std::strcmp(argv[2], "--desktop") == 0)
    {
        tap(120, 16);
        tap(470, 18);
        tap(700, 15);
    }
    tap(480, 70); // Focus the filter frequency row.
    std::vector<uint32_t> px(780 * 285, 0);
    sixteen_screen_surface_t surf{};
    surf.struct_size = sizeof surf;
    surf.version = 2;
    surf.pixels = px.data();
    surf.width = 780;
    surf.height = 285;
    surf.stride = 780;
    sixteen_screen_rect_t dirty[16];
    scr->render(p, &surf, true, dirty, 16);

    // tap the KEY drop-down and render the open menu too
    tap(20, 40);
    std::vector<uint32_t> px2(780 * 285, 0);
    surf.pixels = px2.data();
    scr->render(p, &surf, true, dirty, 16);

    // Tap outside to dismiss the key menu, then open the bank and select a hit.
    tap(30, 200);
    tap(120, 16);
    tap(300, 100);
    std::vector<uint32_t> browser(px.size()), hit(px.size()), degrees(px.size());
    for (auto* image : {&browser, &hit, &degrees})
    {
        if (image == &hit) tap(700, 15);
        if (image == &degrees) tap(220, 135);
        surf.pixels = image->data();
        scr->render(p, &surf, true, dirty, 16);
    }

    const auto write = [](const char* path, const std::vector<uint32_t>& image) {
        FILE* fp = std::fopen(path, "wb");
        if (!fp) return false;
        const int w = 780, h = 285;
        const uint32_t imgSize = w*h*4;
        uint8_t hdr[54] = {'B', 'M'};
        auto put32 = [&](int pos, uint32_t v) {
            for (int i=0; i<4; ++i) hdr[pos+i] = uint8_t(v >> (i*8));
        };
        put32(2, 54+imgSize); put32(10, 54); put32(14, 40); put32(18, w); put32(22, h);
        hdr[26] = 1; hdr[28] = 32; put32(34, imgSize);
        bool ok = std::fwrite(hdr, 1, 54, fp) == 54;
        for (int y=h-1; y>=0 && ok; --y)
            for (int x=0; x<w && ok; ++x)
            {
                const uint32_t color = image[y*w+x];
                const uint8_t bgra[] = {uint8_t(color), uint8_t(color>>8), uint8_t(color>>16), 255};
                ok = std::fwrite(bgra, 1, 4, fp) == 4;
            }
        return std::fclose(fp) == 0 && ok;
    };
    tap(30, 200);
    scr->selector_push(p);
    std::vector<uint32_t> advanced(px.size());
    surf.pixels = advanced.data();
    scr->render(p, &surf, true, dirty, 16);
    // A wide factory name, a sharp key and the longest scale share the output strip.
    scr->selector_push(p);
    const auto* presets = static_cast<const clap_plugin_preset_load_t*>(p->get_extension(p,CLAP_EXT_PRESET_LOAD));
    const bool loaded = presets && presets->from_location(p,CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN,nullptr,
                                                         "effect/jn-basswithrattlebeads");
    tap(20,40);
    tap(340,51);
    tap(120,40);
    tap(340,163);
    std::vector<uint32_t> wide(px.size());
    surf.pixels = wide.data();
    scr->render(p, &surf, true, dirty, 16);
    const bool ok = loaded && write("wide.bmp",wide) && write("advanced.bmp", advanced) && write(out, px) && write("popup.bmp", px2) && write("browser.bmp", browser)
                    && write("hit.bmp", hit) && write("degrees.bmp", degrees);
    scr->on_close(p);
    p->deactivate(p); p->destroy(p);
    clap_entry.deinit();
    return ok ? 0 : 1;
}
