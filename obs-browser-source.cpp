#include "browser-client.hpp"
#include "obs-browser-source.hpp"

#include <obs-module.h>
#include <util/base.h>

#include <memory>
#include <string>
#include <utility>

namespace
{

    constexpr uint32_t kDefaultWidth = 800;
    constexpr uint32_t kDefaultHeight = 600;
    constexpr const char* kDefaultUrl = "https://obsproject.com/browser-source";

    struct BrowserSource
    {
        obs_source_t* source = nullptr;

        std::unique_ptr<BrowserClient> client;

        gs_texture_t* texture = nullptr;
        bool dirty = false;

        std::string pending_url = kDefaultUrl;
        uint32_t pending_width = kDefaultWidth;
        uint32_t pending_height = kDefaultHeight;

        std::string applied_url;
        uint32_t applied_width = 0;
        uint32_t applied_height = 0;
    };

    const char* browser_source_get_name(void*)
    {
        return "Browser Source (Servo, experimental)";
    }

    void browser_source_update(void* data, obs_data_t* settings)
    {
        auto* bs = static_cast<BrowserSource*>(data);

        std::string new_url = obs_data_get_string(settings, "url");

        uint32_t new_width = static_cast<uint32_t>(obs_data_get_int(settings, "width"));

        uint32_t new_height = static_cast<uint32_t>(obs_data_get_int(settings, "height"));

        if (new_width == 0)
            new_width = kDefaultWidth;

        if (new_height == 0)
            new_height = kDefaultHeight;

        bs->pending_url = std::move(new_url);
        bs->pending_width = new_width;
        bs->pending_height = new_height;
    }

    void* browser_source_create(obs_data_t* settings, obs_source_t* source)
    {
        auto* bs = new BrowserSource();

        bs->source = source;

        browser_source_update(bs, settings);

        return bs;
    }

    void browser_source_destroy(void* data)
    {
        auto* bs = static_cast<BrowserSource*>(data);

        bs->client.reset();

        if (bs->texture)
        {
            obs_enter_graphics();
            gs_texture_destroy(bs->texture);
            obs_leave_graphics();
        }

        delete bs;
    }

    void browser_source_get_defaults(obs_data_t* settings)
    {
        obs_data_set_default_string(settings, "url", kDefaultUrl);
        obs_data_set_default_int(settings, "width", kDefaultWidth);
        obs_data_set_default_int(settings, "height", kDefaultHeight);
    }

    obs_properties_t* browser_source_get_properties(void*)
    {
        obs_properties_t* props = obs_properties_create();

        obs_properties_set_flags(props, OBS_PROPERTIES_DEFER_UPDATE);

        obs_properties_add_text(props, "url", "URL", OBS_TEXT_DEFAULT);

        obs_properties_add_int(props, "width", "Width", 1, 8192, 1);

        obs_properties_add_int(props, "height", "Height", 1, 8192, 1);

        return props;
    }

    uint32_t browser_source_get_width(void* data)
    {
        return static_cast<BrowserSource*>(data)->pending_width;
    }

    uint32_t browser_source_get_height(void* data)
    {
        return static_cast<BrowserSource*>(data)->pending_height;
    }

    void browser_source_video_tick(void* data, float)
    {
        auto* bs = static_cast<BrowserSource*>(data);

        const bool client_invalid = !bs->client || !bs->client->IsValid();

        const bool url_changed = bs->pending_url != bs->applied_url;

        // Recreate only when necessary.
        if (client_invalid || url_changed)
        {
            bs->client.reset();

            bs->client = std::make_unique<BrowserClient>(bs->pending_width,
                                                         bs->pending_height,
                                                         bs->pending_url);

            bs->applied_url = bs->pending_url;
            bs->applied_width = bs->pending_width;
            bs->applied_height = bs->pending_height;

            // Existing texture must receive a fresh frame.
            bs->dirty = true;
        }
        else
        {
            // Resize existing WebView without recreating it.
            const bool dimensions_changed =
                bs->pending_width != bs->applied_width || bs->pending_height != bs->applied_height;

            if (dimensions_changed)
            {
                bs->client->Resize(bs->pending_width, bs->pending_height);

                bs->applied_width = bs->pending_width;
                bs->applied_height = bs->pending_height;

                bs->dirty = true;
            }
        }

        if (!bs->client || !bs->client->IsValid())
            return;

        if (bs->client->Tick())
            bs->dirty = true;
    }

    // Graphics operations only.
    // Does not create, destroy, resize, or tick BrowserClient.
    void browser_source_video_render(void* data, gs_effect_t*)
    {
        auto* bs = static_cast<BrowserSource*>(data);

        if (!bs->client || !bs->client->IsValid())
            return;

        const uint32_t width = bs->client->Width();
        const uint32_t height = bs->client->Height();

        // Create or recreate texture when dimensions change.
        if (!bs->texture || gs_texture_get_width(bs->texture) != width
            || gs_texture_get_height(bs->texture) != height)
        {
            if (bs->texture)
                gs_texture_destroy(bs->texture);

            bs->texture = gs_texture_create(width, height, GS_RGBA, 1, nullptr, GS_DYNAMIC);

            bs->dirty = true;
        }

        // Upload latest software-rendered frame.
        if (bs->dirty && bs->texture)
        {
            gs_texture_set_image(bs->texture, bs->client->PixelBuffer(), width * 4, false);

            bs->dirty = false;
        }

        if (!bs->texture)
            return;

        gs_effect_t* default_effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);

        gs_eparam_t* image_param = gs_effect_get_param_by_name(default_effect, "image");

        gs_effect_set_texture(image_param, bs->texture);

        while (gs_effect_loop(default_effect, "Draw"))
        {
            obs_source_draw(bs->texture, 0, 0, 0, 0, false);
        }
    }

}  // namespace

void register_servo_browser_source()
{
    obs_source_info info = {};

    info.id = "servo_browser_source";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;

    info.get_name = browser_source_get_name;
    info.create = browser_source_create;
    info.destroy = browser_source_destroy;
    info.update = browser_source_update;

    info.get_defaults = browser_source_get_defaults;
    info.get_properties = browser_source_get_properties;

    info.update = [](void* data, obs_data_t* settings) { browser_source_update(data, settings); };

    info.get_width = browser_source_get_width;
    info.get_height = browser_source_get_height;

    info.video_tick = browser_source_video_tick;
    info.video_render = browser_source_video_render;

    obs_register_source(&info);
}
