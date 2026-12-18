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
    // move a few values off centre so the sliders show something
    const clap_plugin_params_t* pa = (const clap_plugin_params_t*) p->get_extension(p, CLAP_EXT_PARAMS);
    const sixteen_plugin_screen_t* scr = (const sixteen_plugin_screen_t*) p->get_extension(p, "org.sixteen.screen/2");
    if (! scr)
    {
        std::printf("no screen extension\n");
        return 1;
    }
    scr->on_open(p, 780, 285);
    // simulate touching the filter freq row, then lift: focus lands there
    scr->touch(p, 0, 480, 70);
    scr->touch(p, 2, 480, 70);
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
    scr->touch(p, 0, 20, 40);
    scr->touch(p, 2, 20, 40);
    std::vector<uint32_t> px2(780 * 285, 0);
    surf.pixels = px2.data();
    scr->render(p, &surf, true, dirty, 16);

    // 32-bit BMP, bottom-up
    FILE* fp = std::fopen(out, "wb");
    if (! fp) return 1;
    const int w = 780, h = 285;
    const uint32_t imgSize = w * h * 4;
    uint8_t hdr[54] = {'B', 'M'};
    auto put32 = [&](int at, uint32_t v) { hdr[at] = v & 0xff; hdr[at+1] = (v>>8)&0xff; hdr[at+2]=(v>>16)&0xff; hdr[at+3]=(v>>24)&0xff; };
    put32(2, 54 + imgSize); put32(10, 54); put32(14, 40); put32(18, w); put32(22, h);
    hdr[26] = 1; hdr[28] = 32;
    put32(34, imgSize);
    std::fwrite(hdr, 1, 54, fp);
    for (int y = h - 1; y >= 0; --y)
        for (int x = 0; x < w; ++x)
        {
            uint32_t c = px[y * w + x];
            uint8_t bgra[4] = {(uint8_t) (c & 0xff), (uint8_t) ((c >> 8) & 0xff), (uint8_t) ((c >> 16) & 0xff), 255};
            std::fwrite(bgra, 1, 4, fp);
        }
    std::fclose(fp);
    std::printf("wrote %s\n", out);

    fp = std::fopen("popup.bmp", "wb");
    if (fp)
    {
        std::fwrite(hdr, 1, 54, fp);
        for (int y = h - 1; y >= 0; --y)
            for (int x = 0; x < w; ++x)
            {
                uint32_t c = px2[y * w + x];
                uint8_t bgra[4] = {(uint8_t) (c & 0xff), (uint8_t) ((c >> 8) & 0xff), (uint8_t) ((c >> 16) & 0xff), 255};
                std::fwrite(bgra, 1, 4, fp);
            }
        std::fclose(fp);
        std::printf("wrote popup.bmp\n");
    }
    p->deactivate(p); p->destroy(p);
    clap_entry.deinit();
    return 0;
}
