#include <cmath>
#include <cstdio>

#include <platform/platform.hpp>
#include <platform/types.hpp>

#include <core/lib.hpp>

#include <math/mat3.hpp>
#include <math/math.hpp>
#include <math/transform.hpp>
#include <math/util.hpp>
#include <math/vec2.hpp>
#include <math/vec3.hpp>

#include <core/color.hpp>
#include <core/hash.hpp>
#include <core/logger.hpp>

#include <renderers/renderer.hpp>

#include "assets.hpp"
#include "audio.hpp"
#include "core/memory_arena.hpp"
#include "core/mesh.hpp"
#include "core/string8.hpp"
#include "engine.hpp"
#include "engine/hugin_file_formats.hpp"
#include "gameplay.hpp"
#include "globals.hpp"
#include "gui/imgui.hpp"
#include "hm_assert.hpp"
#include "math/mat4.hpp"
#include "math/quat.hpp"
#include "profiling.hpp"

struct EnemyBehaviour {
    vec2 spawn_point;
    vec2 center_point;
};

inline auto to_ndc(i32 pixels, i32 range) -> f32 {
    auto x = range / 2;
    return (static_cast<f32>(pixels) / static_cast<f32>(x)) - 1;
}

inline f32 rotate_x(f32 x, f32 y, f32 degree) {
    return cos(degree) * x - sin(degree) * y;
}

inline f32 rotate_y(f32 x, f32 y, f32 degree) {
    return sin(degree) * x + cos(degree) * y;
}

ENGINE_GET_SOUND_SAMPLES(get_sound_samples) {
    auto* engine = (EngineState*)memory->permanent;
    auto* audio_system = &engine->audio;
    auto* game_assets = engine->assets;
    HM_ASSERT(num_samples >= 0);
    SoundBuffer buffer;
    buffer.tone_hz = 220;
    buffer.samples_per_second = 48000;
    buffer.sample_size_in_bytes = SoundSampleSize;
    // Shouldnt this be just num_samples??
    buffer.num_samples = num_samples;
    buffer.samples = allocate<i16>(*g_transient, buffer.num_samples);
    for (auto i = 0; i < buffer.num_samples; i++) {
        buffer.samples[i] = 0;
    }

    for (auto& ps : audio_system->playing_sounds) {
        if (ps.audio == nullptr) {
            LoadedAudio* loaded_audio = get_audio(game_assets, ps.id);
            if (audio_system) {
                ps.audio = loaded_audio;
            }
            else {
                load_audio(game_assets, ps.id);
            }
        }
    }

    for (auto& ps : audio_system->playing_sounds) {
        if (ps.audio != nullptr) {
            uint32_t target_buf_idx = 0;
            i16* src_buffer = (i16*)ps.audio->data;
            auto start_src_idx = ps.curr_sample;
            auto end_src_idx = ps.audio->sample_count;
            end_src_idx = hm::min(start_src_idx + buffer.num_samples, ps.audio->sample_count);
            while (start_src_idx < end_src_idx) {
                // NOTE: We need to handle this better when we get more sounds
                buffer.samples[target_buf_idx++] += (src_buffer[start_src_idx++] / 4);
            }

            ps.curr_sample = end_src_idx;
        }
    }

    return buffer;
}

ENGINE_UPDATE_AND_RENDER(update_and_render) {
    auto* state = (EngineState*)engine_memory->permanent;
    // const f32 ratio = static_cast<f32>(app_input->client_width) / static_cast<f32>(app_input->client_height);

    global_debug_table = Platform->debug_table;

    if (!state->is_initialized) {
        state->permanent.init(static_cast<u8*>(engine_memory->permanent) + sizeof(EngineState),
            Permanent_Memory_Block_Size - sizeof(EngineState));

        state->task_system.queue = Platform->work_queue;
        TaskSystem* task_system = &state->task_system;
        for (u32 i = 0; i < array_length(task_system->tasks); i++) {
            TaskWithMemory* task = task_system->tasks + i;
            // TODO: Look into this? I think this is old and can be removed
            task->memory = state->permanent.allocate_arena(KiloBytes(1));
        }

        state->pointer.x = 200;
        state->pointer.y = 200;

        state->assets = initialize_game_assets(&state->permanent);

        auto bitmap_id = get_first_bitmap_id(state->assets, AssetGroupId_PlayerSpaceShip);
        {
            auto player = get_bitmap_meta(state->assets, bitmap_id);
            state->player = default_entity(&player);
            state->player.P = vec2(300.5f, 300.5f);
        }

        state->player_projectiles.init(state->permanent, 100);
        state->enemies.init(state->permanent, 100);
        state->explosions.init(state->permanent, 100);

        init_audio_system(&state->audio, &state->permanent);

        state->camera = camera_init(90.0f, 0.0f, vec3(0.0f, 0.0f, -3.0f));

        {
            state->handle_background = renderer->create_framebuffer( //
                app_input->client_width,                             //
                app_input->client_height                             //
            );
            const i32 pixel_size = 1;
            state->handle_3D = renderer->create_framebuffer( //
                app_input->client_width / pixel_size,        //
                app_input->client_height / pixel_size        //
            );
            state->handle_UI = renderer->create_framebuffer( //
                app_input->client_width,                     //
                app_input->client_height                     //
            );
        }

        state->is_initialized = true;
    }

    if (state->ui_context == nullptr) {

        auto font_id = get_first_font_id(state->assets, AssetGroupId_Fonts_Ubuntu);
        LoadedFont* font = get_font(state->assets, font_id);
        if (font) {
            state->ui_context = UI_CreateContext(&state->permanent);
            UI_SetContext(state->ui_context);
            UI_SetFont(font_id.value, font);
            renderer->add_texture(font_id.value, font->bitmap, font->bitmap_width, font->bitmap_height, font->bitmap_size_per_pixel);
            UI_SetContext(nullptr);
        }
    }

    BEGIN_BLOCK("prepare_frame");
    clear_transient();
    remove_finished_sounds(&state->audio);

    const i32 client_width = app_input->client_width;
    const i32 client_height = app_input->client_height;
    const f32 aspect_ratio = (f32)client_width / (f32)client_height;

    const vec2 screen_center = vec2(app_input->client_width / 2.0f, app_input->client_height / 2.0f);

    auto& time = state->time;
    auto is_new_second = static_cast<i32>(time.t) < static_cast<i32>(time.t + app_input->dt);
    if (is_new_second) {
        time.fps = time.num_frames_this_second;
        time.num_frames_this_second = 0;
    }
    time.dt = app_input->dt;
    time.t += time.dt;
    time.num_frames_this_second++;
    END_BLOCK();

    //  TODO: Gotta set this on hot reload
    // END_BLOCK();

    // endregion

    {
        TIMED_BLOCK("game_update");
        auto& input = app_input->input;

        camera_update_keyboard(state->camera, app_input->input);

        // Debug based input
        {
            if (input.tab.is_pressed_this_frame()) {
                state->show_profile_window = !state->show_profile_window;
            }
        }
        // Update based on input
        {
            if (input.space.is_pressed_this_frame()) {

                AudioId audio_id = get_first_audio(state->assets, AssetGroupId_Audio_Laser);
                play_audio(&state->audio, audio_id);

                auto proj_meta = get_first_bitmap_meta(state->assets, AssetGroupId_Projectile);
                auto pos = state->player.P;
                f32 width = (f32)proj_meta.dim[0];
                f32 height = (f32)proj_meta.dim[1];
                pos.y = pos.y + height * 0.7f;
                pos.x = pos.x + 0.5f * width - 0.5f * proj_meta.dim[0];

                Entity p = default_entity(&proj_meta);
                p.P = pos;

                state->player_projectiles.push(p);
            }

            const auto max_speed = 300.0f;
            const f32 acc = 60.0f;

            vec2 direction = {};

            if (input.w.ended_down) {
                direction.y = 1.0f;
            }
            if (input.s.ended_down) {
                direction.y = -1.0f;
            }
            if (input.a.ended_down) {
                direction.x = -1.0f;
            }
            if (input.d.ended_down) {
                direction.x = 1.0f;
            }
            normalize(direction);
            vec2 accelaration = direction * acc;

            auto& player = state->player;
            if (accelaration.x != 0.0) {
                const auto new_speed_x = player.speed.x + accelaration.x;
                player.speed.x = hm::min(hm::max(new_speed_x, -max_speed), max_speed);
            }
            else {
                if (player.speed.x < 0.0f) {
                    player.speed.x = fmax(player.speed.x + acc, 0.0f);
                }
                else if (player.speed.x > 0.0f) {
                    player.speed.x = fmin(player.speed.x - acc, 0.0f);
                }
            }

            if (accelaration.y != 0.0) {
                const auto new_speed_y = player.speed.y + accelaration.y;
                player.speed.y = hm::min(hm::max(new_speed_y, -max_speed), max_speed);
            }
            else {
                if (player.speed.y < 0.0f) {
                    player.speed.y = fmax(player.speed.y + acc, 0.0f);
                }
                else if (player.speed.y > 0.0f) {
                    player.speed.y = fmin(player.speed.y - acc, 0.0f);
                }
            }

            if (mag(player.speed) > max_speed) {
                player.speed = normalized(player.speed) * max_speed;
            }

            player.P = update_position(player.P, player.speed, player.scale, time.dt, (f32)app_input->client_width,
                (f32)app_input->client_height);
        }

        // Update static
        state->enemy_timer += app_input->dt;
        if (state->enemy_timer > 0.3) {
            state->enemy_timer = 0;

            auto enemy_meta = get_first_bitmap_meta(state->assets, AssetGroupId_EnemySpaceShip);
            Entity enemy = default_entity(&enemy_meta);
            enemy.P = vec2(100.0f, (f32)app_input->client_height);
            enemy.rotation = PI;

            state->enemies.push(enemy);
        }

        const auto projectile_speed = 1200.0f;
        for (auto& proj : state->player_projectiles) {
            proj.P.y += projectile_speed * time.dt;
        }

        for (u64 e = 0; e < state->explosions.size(); e++) {
            auto& ex = state->explosions[e];
            if (ex.progress > 1.0f) {
                state->explosions.remove_and_dec(&e);
            }
            else {
                ex.progress += (time.dt * 2.0f);
            }
        }

        // Update enemies
        for (u64 i = 0; i < state->enemies.size();) {
            auto& enemy = state->enemies[i];
            enemy.P.y += -400.0f * time.dt;
            enemy.progress += time.dt;

            if (enemy.P.y + enemy.scale.y <= 0.0) {
                state->enemies.remove(i);
            }
            else {
                i++;
            }
        }

        // Update projectile
        for (u64 i = 0; i < state->player_projectiles.size();) {
            auto pos = state->player_projectiles[i].P;
            vec2 bottom_left = vec2(0, 0);
            vec2 top_right = vec2((f32)app_input->client_width, (f32)app_input->client_height);
            if (!hm::in_rect(pos, bottom_left, top_right)) {
                state->player_projectiles.remove(i);
                continue;
            }
            else {
                i++;
            }
        }

        for (u64 i = 0; i < state->player_projectiles.size(); i++) {
            auto* proj = &state->player_projectiles[i];
            mat3 rot_mat = mat3_rotate(proj->rotation);
            mat3 scale_mat = mat3_scale(proj->scale);
            mat3 proj_to_world = rot_mat * scale_mat;

            vec3 bl_p = proj_to_world * vec3(proj->vertices[0], 0.0) + vec3(proj->P, 0.0);
            vec3 tl_p = proj_to_world * vec3(proj->vertices[1], 0.0) + vec3(proj->P, 0.0);
            vec3 tr_p = proj_to_world * vec3(proj->vertices[2], 0.0) + vec3(proj->P, 0.0);
            vec3 br_p = proj_to_world * vec3(proj->vertices[3], 0.0) + vec3(proj->P, 0.0);

            for (u64 e = 0; e < state->enemies.size(); e++) {
                auto* enemy = &state->enemies[e];
                mat3 to_enemy_model = inverse(mat3_rotate(enemy->rotation) * mat3_scale(enemy->scale));
                vec3 bl_m = to_enemy_model * (bl_p - vec3(enemy->P, 0.0));
                vec3 tl_m = to_enemy_model * (tl_p - vec3(enemy->P, 0.0));
                vec3 tr_m = to_enemy_model * (tr_p - vec3(enemy->P, 0.0));
                vec3 br_m = to_enemy_model * (br_p - vec3(enemy->P, 0.0));

                vec2 enemy_min = enemy->vertices[0]; // e.g. bottom-left in enemy space
                vec2 enemy_max = enemy->vertices[2]; // e.g. top-right in enemy space
                if (hm::in_rect(bl_m.xy(), enemy_min, enemy_max) || hm::in_rect(tl_m.xy(), enemy_min, enemy_max) ||
                    hm::in_rect(tr_m.xy(), enemy_min, enemy_max) || hm::in_rect(br_m.xy(), enemy_min, enemy_max)) {

                    BitmapMeta ex_meta = get_first_bitmap_meta(state->assets, AssetGroupId_Explosion);
                    Entity* explosion = state->explosions.push();
                    *explosion = default_entity(&ex_meta);
                    explosion->P = enemy->P;

                    AudioId audio_id = get_first_audio(state->assets, AssetGroupId_Audio_Explosion);
                    play_audio(&state->audio, audio_id);

                    state->enemies.remove_and_dec(&e);
                    state->player_projectiles.remove_and_dec(&i);
                    break;
                }
            }
        }
    }

    ///////////////////////////
    //// Rendering ////////////
    ///////////////////////////

    {
        TIMED_BLOCK("Render_3D");
        RenderGroup group = {};
        group.push_buffer_size = 0;
        group.max_push_buffer_size = MegaBytes(4);
        group.push_buffer = allocate<u8>(*g_transient, group.max_push_buffer_size);
        group.sort_keys.init(g_transient, 1024);
        group.sort_entries_offset.init(g_transient, 1024);

        auto* clear = PushRenderElement(&group, RenderEntryClearCheckPattern, 0);
        clear->color1 = REALLY_DARK_GREY;
        clear->color2 = DARK_GREY;

        if (false) {
            vec3 center = vec3(app_input->client_width / 2.0f, app_input->client_height / 2.0f, 0.0f);
            const i32 length = 20;
            vec3 end_points[] = {
                vec3(center.x + length, center.y, 0.0f),
                vec3(center.x + length * cosf((1 * PI) / 8.0f), center.y + length * sinf((1 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((2 * PI) / 8.0f), center.y + length * sinf((2 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((3 * PI) / 8.0f), center.y + length * sinf((3 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((4 * PI) / 8.0f), center.y + length * sinf((4 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((5 * PI) / 8.0f), center.y + length * sinf((5 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((6 * PI) / 8.0f), center.y + length * sinf((6 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((7 * PI) / 8.0f), center.y + length * sinf((7 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((8 * PI) / 8.0f), center.y + length * sinf((8 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((9 * PI) / 8.0f), center.y + length * sinf((9 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((10 * PI) / 8.0f), center.y + length * sinf((10 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((11 * PI) / 8.0f), center.y + length * sinf((11 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((12 * PI) / 8.0f), center.y + length * sinf((12 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((13 * PI) / 8.0f), center.y + length * sinf((13 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((14 * PI) / 8.0f), center.y + length * sinf((14 * PI) / 8.0f), 0.0f),
                vec3(center.x + length * cosf((15 * PI) / 8.0f), center.y + length * sinf((15 * PI) / 8.0f), 0.0f),
                center,
            };

            Assert(global_color_palette.count() >= ArrayCount(end_points));

            for (u32 i = 0; i < ArrayCount(end_points); i++) {
                auto* line = PushRenderElement(&group, RenderEntryLine, 0);
                line->start = center;
                line->end = end_points[i];
                line->color = global_color_palette[i];
            }
        }

        const f32 size = 100.0f;
        if (false) {
            vec2 center = vec2(app_input->client_width / 2.0f, app_input->client_height / 2.0f);
            auto* circle = PushRenderElement(&group, RenderEntryCircle, 0);
            circle->P = center;
            circle->radius = 16.0f;
            circle->color = global_color_palette[0];
        }

        if (false) {
            vec2 center = vec2(app_input->client_width / 2.0f, app_input->client_height / 2.0f);
            auto* circle = PushRenderElement(&group, RenderEntryFilledCircle, 0);
            circle->P = center;
            circle->radius = 16.0f;
            circle->color = global_color_palette[0];
        }
        if (false) {
            vec3 center = { app_input->client_width / 16.0f, app_input->client_height / 16.0f, 0.0f };
            auto* triangle = PushRenderElement(&group, RenderEntryFilledTriangle, 0);
            triangle->vertices[0] = vec3(5.0f, 1.0f, 1.0f);
            triangle->vertices[1] = vec3(10.0f, 0.0f, 1.0f);
            triangle->vertices[2] = vec3(15.0f, 0.0f, 1.0f);
            triangle->color = global_color_palette[0];
        }
        if (false) {
            vec2 center = vec2(app_input->client_width / 2.0f, app_input->client_height / 2.0f);
            auto* triangle = PushRenderElement(&group, RenderEntryShadedTriangle, 0);
            f32 t = (f32)app_input->t;
            // t = PI + 0.1;
            triangle->vertices[0] = center;
            triangle->vertices[1] = (vec2(cosf(t), sinf(t)) * size) + center;
            triangle->vertices[2] = vec2(size, 0.0f) + center;
            triangle->h0 = 0.0;
            triangle->h1 = 0.0;
            triangle->h2 = 1.0;
            triangle->color = global_color_palette[0];
        }

        if (true) {
            auto bitmap_id = get_first_bitmap_id(state->assets, AssetGroupId_CheckerBoard);
            auto bitmap = get_bitmap(state->assets, bitmap_id);

            MeshId tea_pot_id = get_first_mesh_id(state->assets, AssetGroupId_Mesh_TeaPot);
            LoadedMesh* teapot_mesh = get_mesh(state->assets, tea_pot_id);

            MeshId cube_id = get_first_mesh_id(state->assets, AssetGroupId_Mesh_Cube);
            LoadedMesh* cube_mesh = get_mesh(state->assets, cube_id);
            vec3 teapot_P = vec3(0, -1.0, 4);
            if (cube_mesh) {
                vec3 center = vec3(app_input->client_width / 2.0f, app_input->client_height / 2.0f, 1.0f);
                auto* light_el = PushRenderElement(&group, RenderEntryTriMesh, 0);
                light_el->model.vertices = cube_mesh->vertices;
                light_el->model.uv = cube_mesh->uv;
                light_el->model.normals = cube_mesh->normals;

                light_el->model.triangles = cube_mesh->triangles;
                light_el->model.uv_indices = cube_mesh->uv_indices;
                light_el->model.normal_indices = cube_mesh->normal_indices;

                light_el->instances = Array<MeshInstance>::create(1, g_transient);

                const vec3 up(0.0f, 1.0f, 0.0f);
                auto colors = Array<vec4>::create(1, *g_transient);
                colors[0] = WHITE;
                vec3 P = vec3(sin((f32)app_input->t) * 3.0f, 1.0f, 1.0f);
                light_el->instances[0].transform.scale = vec3(0.1f, 0.1f, 0.1f);
                light_el->instances[0].transform.position = P;
                light_el->instances[0].transform.rotation = angle_axis(0, up);
                light_el->instances[0].colors = colors;
                light_el->instances[0].material = {
                    .gls = 1.0f,      //
                    .specular = {},   //
                    .diffuse = {},    //
                    .ambient = {},    //
                    .emission = WHITE //
                };
                //*group.lights.push() = PointLight(WHITE, P, 10.0f);
                vec3 look_dir = normalized(teapot_P + vec3(0.0f, 0.75f, 0.0f) - P);
                *group.lights.push() = SpotLight(WHITE, P, look_dir, PI / 6, 10.0f);
            }

            if (bitmap && teapot_mesh) {
                renderer->add_texture(bitmap_id.value, bitmap->data, bitmap->width, bitmap->height, sizeof(u32));

                vec3 center = vec3(app_input->client_width / 2.0f, app_input->client_height / 2.0f, 1.0f);
                auto* mesh_el = PushRenderElement(&group, RenderEntryTriMesh, 0);
                mesh_el->model.vertices = teapot_mesh->vertices;
                mesh_el->model.uv = teapot_mesh->uv;
                mesh_el->model.normals = teapot_mesh->normals;
                mesh_el->model.triangles = teapot_mesh->triangles;
                mesh_el->model.uv_indices = teapot_mesh->uv_indices;
                mesh_el->model.normal_indices = teapot_mesh->normal_indices;

                mesh_el->instances = Array<MeshInstance>::create(1, g_transient);

                const vec3 up(0.0f, 1.0f, 0.0f);
                const vec3 right(1.0f, 0.0f, 0.0f);
                mesh_el->instances[0].transform.scale = vec3(1.0f, 1.0f, 1.0f);
                mesh_el->instances[0].transform.position = vec3(0, -1.0, 4);
                mesh_el->instances[0].transform.rotation = angle_axis((f32)app_input->t * 0.5f, up);
                auto colors = Array<vec4>::create(1, *g_transient);
                colors[0] = WHITE;
                mesh_el->instances[0].colors = colors;
                mesh_el->instances[0].texture_id = TextureId{ .v = 0 };
                mesh_el->instances[0].texture_wrap_mode = TextureWrapMode__Stretch;
                mesh_el->instances[0].material = {
                    .gls = 51.2f, //
                    .specular = vec4(0.582f, 0.557f, 0.491f, 1.0f),
                    .diffuse = vec4(0.659f, 0.608f, 0.475f, 1.0f),
                    .ambient = vec4(0.217f, 0.200f, 0.156f, 1.0f),
                    .emission = {} //
                };
                mesh_el->instances[0].shadow = true;

                auto* plane_mesh = PushRenderElement(&group, RenderEntryTriMesh, 0);
                generate_plane_mesh(&plane_mesh->model, g_transient);

                plane_mesh->instances = Array<MeshInstance>::create(1, g_transient);
                plane_mesh->instances[0].transform.scale = vec3(5.0f, 1.0f, 5.0f);
                plane_mesh->instances[0].transform.position = vec3(0, -1.0f, 4);
                plane_mesh->instances[0].transform.rotation = angle_axis(0, up);
                plane_mesh->instances[0].colors = global_color_palette.to_array();
                plane_mesh->instances[0].texture_id = TextureId{ .v = (i32)bitmap_id.value };
                plane_mesh->instances[0].material = { .gls = 32.0f, .specular = WHITE, .diffuse = WHITE, .ambient = {}, .emission = {} };
                plane_mesh->instances[0].shadow = true;

                plane_mesh->model.uv[0] = vec2(0.0f, 0.0f);
                plane_mesh->model.uv[1] = vec2(0.0f, 5.0f);
                plane_mesh->model.uv[2] = vec2(5.0f, 5.0f);
                plane_mesh->model.uv[3] = vec2(5.0f, 0.0f);
            }
        }

        {
            group.world_to_view = camera_get_view(state->camera);
            group.view_to_clip = perspective(60.0f, aspect_ratio, 0.1, 1000.0);
            group.camera_position = vec4(state->camera.m_position, 1.0f);
            renderer->render(thread_context, false, &group, state->handle_3D);
        }
    }
    if (false) {
        // TIMED_BLOCK("render_game");
        RenderGroup group{};
        group.push_buffer_size = 0;
        group.max_push_buffer_size = MegaBytes(4);
        group.push_buffer = allocate<u8>(*g_transient, group.max_push_buffer_size);
        group.sort_keys.init(g_transient, 1024);
        group.sort_entries_offset.init(g_transient, 1024);

        // auto* clear = PushRenderElement(&group, RenderEntryClear, 0);
        // clear->color = vec4(0.0f, 0.0f, 0.0, 0.0);

        {
            f32 direction = clamp(state->player.speed.x, -1.0, 1.0);
            //        state->player.rotation += app_input->dt; state->player.scale = vec2(1.0f, 1.0f);
            // state->player.rotation += app_input->dt;
            state->player.scale = vec2(1.0f, 1.0f);
            state->player.P = vec2(24.0f, 29.0f);
            auto bitmap_id = get_first_bitmap_id(state->assets, AssetGroupId_WoodenCrate);
            auto bitmap = get_bitmap(state->assets, bitmap_id);
            if (bitmap) {
                i32 width = bitmap->width;
                i32 height = bitmap->height;
                void* data = bitmap->data;
                renderer->add_texture(bitmap_id.value, data, width, height, sizeof(u32));

                auto& player = state->player;
                auto* render_bm = PushRenderElement(&group, RenderEntryBitmap, 0);
                render_bm->quad = { .bl = { 0, 0 }, .tl = { 0, 600 }, .tr = { 600, 600 }, .br = { 600, 0 } };
                render_bm->offset = { 0, 0 }, render_bm->scale = { 1, 1 };
                render_bm->rotation = player.rotation;
                render_bm->texture_id = bitmap_id.value;
                render_bm->uv_min = { 0, 0 };
                render_bm->uv_max = { 600, 600 };
            }
        }

        if (false) {

            auto bitmap_id = get_first_bitmap_id(state->assets, AssetGroupId_EnemySpaceShip);
            auto bitmap = get_bitmap(state->assets, bitmap_id);

            if (bitmap) {
                i32 width = bitmap->width;
                i32 height = bitmap->height;
                void* data = bitmap->data;
                renderer->add_texture(bitmap_id.value, data, width, height, sizeof(u32));

                for (auto& enemy : state->enemies) {
                    auto* render_el = PushRenderElement(&group, RenderEntryBitmap, 0);
                    render_el->quad = {
                        .bl = enemy.vertices[0],
                        .tl = enemy.vertices[1],
                        .tr = enemy.vertices[2],
                        .br = enemy.vertices[3],
                    };
                    render_el->offset = enemy.P;
                    render_el->scale = enemy.scale;
                    render_el->rotation = enemy.rotation;
                    render_el->texture_id = bitmap_id.value;
                }
            }
        }

        if (false) {
            if (state->player_projectiles.size() != 0) {
                auto bitmap_id = get_first_bitmap_id(state->assets, AssetGroupId_Projectile);
                auto bitmap = get_bitmap(state->assets, bitmap_id);
                if (bitmap) {
                    i32 width = bitmap->width;
                    i32 height = bitmap->height;
                    void* data = bitmap->data;
                    renderer->add_texture(bitmap_id.value, data, width, height, sizeof(u32));
                }
                for (auto& proj : state->player_projectiles) {
                    if (bitmap) {
                        auto* rendel_el = PushRenderElement(&group, RenderEntryBitmap, 0);
                        rendel_el->quad = {
                            .bl = proj.vertices[0],
                            .tl = proj.vertices[1],
                            .tr = proj.vertices[2],
                            .br = proj.vertices[3],
                        };
                        rendel_el->offset = proj.P;
                        rendel_el->scale = proj.scale;
                        rendel_el->rotation = proj.rotation;
                        rendel_el->texture_id = bitmap_id.value;
                    }
                }
            }
        }
        if (false) {
            if (state->explosions.size() != 0) {
                for (auto& ex : state->explosions) {
                    auto bitmap_id =
                        get_closest_bitmap_id(state->assets, AssetGroupId_Explosion, AssetTag_ExplosionProgress, ex.progress);
                    auto meta = get_bitmap_meta(state->assets, bitmap_id);
                    auto bbox = get_bbox(&meta);
                    auto bitmap = get_bitmap(state->assets, bitmap_id);

                    if (bitmap) {
                        i32 width = bitmap->width;
                        i32 height = bitmap->height;
                        void* data = bitmap->data;
                        renderer->add_texture(bitmap_id.value, data, width, height, sizeof(u32));
                    }
                    if (bitmap) {
                        auto* rendel_el = PushRenderElement(&group, RenderEntryBitmap, 0);
                        rendel_el->quad = { .bl = bbox.bl, .tl = bbox.tl, .tr = bbox.tr, .br = bbox.br };
                        rendel_el->offset = ex.P;
                        rendel_el->scale = ex.scale;
                        rendel_el->rotation = ex.rotation;
                        rendel_el->texture_id = bitmap_id.value;
                    }
                }
            }
        }

        {
            TIMED_BLOCK("game_render");
            renderer->render(thread_context, false, &group, state->handle_3D);
        }
    }
    if (false) {
        if (state->ui_context) {
            UI_SetContext(state->ui_context);
            Mouse* mouse = &app_input->input.mouse;
            UI_Begin(mouse, client_width, client_height);
            UI_SetLayout({ .layout_direction = UI_Direction_Right });
            vec4 background_color = vec4(0.114f, 0.125f, 0.294f, 0.706f);
            UI_ScopedBackgroundColor(background_color);
            UI_WindowFull("Execution time", UI_Fixed(0.0f), UI_Fixed(50.0f), UI_Pixels(800.0f), UI_Pixels(500.0f)) {
                UI_Text("Frame profiling");
            }
            UI_End();

            RenderGroup ui_render_group{};
            ui_render_group.push_buffer_size = 0;
            ui_render_group.max_push_buffer_size = MegaBytes(64);
            ui_render_group.push_buffer = allocate<u8>(*g_transient, ui_render_group.max_push_buffer_size);
            ui_render_group.sort_keys.init(g_transient, 2 * 2048);
            ui_render_group.sort_entries_offset.init(g_transient, 2 * 2048);
            auto* clear = PushRenderElement(&ui_render_group, RenderEntryClear, -1);
            clear->color = vec4(0.0f, 0.0f, 0.0, 0.0);

            UI_Generate_Render_Commands(&ui_render_group);
            BEGIN_BLOCK("gui_render");
            renderer->render(thread_context, true, &ui_render_group, state->handle_UI);
            END_BLOCK();
        }
    }

    if (state->show_profile_window) {
        DebugState* debug_state = (DebugState*)engine_memory->debug.memory;
        if (state->ui_context && debug_state->is_initialized) {
            {
                TIMED_BLOCK("gui_create");

                const i32 current_frame_idx = (debug_state->processed_frame_count) % Historic_Frame_Count;
                const i32 previous_frame_idx = (debug_state->processed_frame_count - 1) % Historic_Frame_Count;

                UI_SetContext(state->ui_context);
                Mouse* mouse = &app_input->input.mouse;
                UI_Begin(mouse, client_width, client_height);
                UI_SetLayout({ .layout_direction = UI_Direction_Right });
                vec4 background_color = vec4(0.114f, 0.125f, 0.294f, 0.706f);
                vec4 title_background_color = vec4(0.078f, 0.471f, 0.078f, 1.0f);
                vec4 red = vec4(0.471f, 0.078f, 0.078f, 1.0f);
                UI_ScopedBackgroundColor(background_color);
                UI_ScopedFlexDirection(UI_FlexDirection_Row);
                UI_ScopedPadding({ 10.0f });
                UI_WindowFull("Execution time", UI_Fixed(0.0f), UI_Fixed(50.0f), UI_Pixels(800.0f), UI_Pixels(500.0f)) {
                    UI_Text("Frame profiling");
                    {
                        vec4 grey = vec4(0.498f, 0.498f, 0.498f, 1.0f);
                        vec4 white = vec4(0.784f, 0.784f, 0.784f, 1.0f);
                        UI_ScopedPadding({ 0.0f });
                        UI_ScopedFlexDirection(UI_FlexDirection_Column);
                        UI_WindowFull("Frame window", {}, {}, UI_Grow(1.0f), UI_Grow(1.0f)) {
                            for (u32 frame_idx = 0; frame_idx < Historic_Frame_Count; frame_idx++) {
                                vec4 color = frame_idx % 2 == 0 ? grey : white;

                                f32 fraction = 0.0f;
                                u32 frame_node_index = debug_state->historic_frame_indices[frame_idx];
                                if (frame_node_index != Nil_Index) {
                                    ProfileNode* frame_node = &debug_state->node_forest.nodes[frame_node_index];
                                    f32 full_frame_duration_ms = frame_node->value_v2.v[0];
                                    f32 frame_duration_before_sleep_ms = frame_node->value_v2.v[1];
                                    // TODO: This is not correct, should divide by TARGET frame duration
                                    fraction = frame_duration_before_sleep_ms / full_frame_duration_ms;
                                }
                                // fraction = 0.8f;

                                if (frame_idx == debug_state->current_inspecting_frame) {
                                    color = vec4(0.039f, 0.498f, 0.498f, 1.0f);
                                }
                                else if ((debug_state->processed_frame_count) % Historic_Frame_Count == frame_idx) {
                                    color = RED;
                                }
                                else if ((debug_state->processed_frame_count - 1) % Historic_Frame_Count == frame_idx) {
                                    color = vec4(0.039f, 0.498f, 0.078f, 1.0f);
                                }
                                CString8 id = string8_format(g_transient, "frame_block_%d", frame_idx);
                                UI_ScopedBackgroundColor(color);
                                /*if (UI_Box(id, UI_Grow(1.0f), UI_Grow(1.0f)).click_released) {*/
                                /*    if (debug_state->current_inspecting_frame =frame_idx i) {*/
                                /*        debug_state->current_inspecting_frame = u64_max;*/
                                /*    }*/
                                /*    else {*/
                                /*        debug_state->current_inspecting_frame frame_idx i;*/
                                /*    }*/
                                /*}*/

                                UI_ScopedFlexDirection(UI_FlexDirection_Row);
                                UI_WindowFull(id, {}, {}, UI_Grow(1.0f), UI_Grow(1.0f)) {
                                    CString8 id1 = string8_format(g_transient, "frame_block_1_%d", frame_idx);
                                    CString8 id2 = string8_format(g_transient, "frame_block_2_%d", frame_idx);
                                    bool click_released =
                                        UI_Box(id1, UI_Grow(1.0f), UI_PercentOfParent(1.0f - fraction)).click_released;
                                    if (fraction > 0.0f) {
                                        vec4 blue2 = vec4(0.039f, 0.196f, 0.784f, 1.0f);
                                        vec4 fraction_color = lerp(blue2, 0.5f, color);
                                        UI_ScopedBackgroundColor(fraction_color);
                                        click_released = click_released ||
                                            UI_Box(id2, UI_Grow(1.0f), UI_PercentOfParent(fraction)).click_released;
                                    }
                                    if (click_released) {
                                        if (debug_state->current_inspecting_frame == frame_idx) {
                                            debug_state->current_inspecting_frame = u64_max;
                                            for (u32 thread_idx = 0; thread_idx < TOTAL_THREAD_COUNT; thread_idx++) {
                                                debug_state->thread_breadcrumbs[thread_idx].clear();
                                            }
                                        }
                                        else {
                                            debug_state->current_inspecting_frame = frame_idx;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    u64 inspecting_frame_number = debug_state->current_inspecting_frame == u64_max ?
                        debug_state->processed_frame_count - 1 :
                        debug_state->current_inspecting_frame;

                    u32 inspecting_frame_index = debug_state->historic_frame_indices[inspecting_frame_number % Historic_Frame_Count];
                    Assert(inspecting_frame_index < PrintEventNode_Count);

                    ProfileNode* debug_nodes = debug_state->node_forest.nodes;
                    ProfileNode* frame_node = &debug_nodes[inspecting_frame_index];
                    Assert(frame_node->kind == PrintDebugEventType_Frame);

                    u64 frame_clock_start = frame_node->clock_start;
                    u64 frame_clock_end = frame_node->clock_end;
                    u64 frame_cycle_count = frame_clock_end - frame_clock_start;
                    f32 full_frame_duration_ms = frame_node->value_v2.v[0];
                    ProfileNode* thread_node = &debug_nodes[frame_node->first_kid_idx];
                    {
                        f32 frame_duration_before_sleep_ms = frame_node->value_v2.v[1];
                        UI_Text(string8_format(g_transient, "Frame duration: %.2f ms", frame_duration_before_sleep_ms));
                    }
                    // Average frame duration
                    {
                        if (current_frame_idx == 0) {
                            debug_state->avg_frame_duration_ms = 0.0f;
                            for (u32 i = 0; i < Historic_Frame_Count; i++) {
                                u32 historic_index = debug_state->historic_frame_indices[i];
                                if (historic_index != Nil_Index) {
                                    ProfileNode* historic_node = &debug_state->node_forest.nodes[historic_index];
                                    debug_state->avg_frame_duration_ms += historic_node->value_v2.v[1];
                                }
                            }
                            debug_state->avg_frame_duration_ms /= Historic_Frame_Count;
                            printf("Avg frame duration: %.2f\n", debug_state->avg_frame_duration_ms);
                        }
                        UI_Text(string8_format(g_transient, "Avg frame duration: %.2f ms", debug_state->avg_frame_duration_ms));
                    }

                    for (u32 thread_idx = 0; thread_idx < TOTAL_THREAD_COUNT; thread_idx++) {
                        u64 parent_node_clock_start = frame_node->clock_start;
                        u64 parent_node_clock_end = frame_node->clock_end;
                        u64 parent_node_cycle_count = parent_node_clock_end - parent_node_clock_start;

                        i32 block_idx = 0;
                        Assert(thread_node->kind == PrintDebugEventType_Thread);
                        u32 node_idx = thread_node->first_kid_idx;

                        StackList<const char*, 10> breadcrumb_guids = {};
                        if (!debug_state->thread_breadcrumbs[thread_idx].is_empty()) {
                            auto& breadcrumbs = debug_state->thread_breadcrumbs[thread_idx];
                            for (i32 i = 0; i < breadcrumbs.count(); i++) {
                                u32 curr_node_idx = node_idx;
                                i32 local_block_idx = 0;
                                while (curr_node_idx != Nil_Index && local_block_idx < breadcrumbs[i]) {
                                    curr_node_idx = debug_nodes[curr_node_idx].next_sib_idx;
                                    local_block_idx++;
                                }
                                if (curr_node_idx != Nil_Index) {
                                    ProfileNode* parent_node = &debug_nodes[curr_node_idx];
                                    node_idx = parent_node->first_kid_idx;
                                    parent_node_clock_start = parent_node->clock_start;
                                    parent_node_clock_end = parent_node->clock_end;
                                    parent_node_cycle_count = parent_node_clock_end - parent_node_clock_start;

                                    breadcrumb_guids.push(debug_nodes[curr_node_idx].GUID);
                                }
                            }
                        }

                        UI_ScopedBackgroundColor(red);
                        UI_WindowFull("Block1", {}, {}, UI_Grow(1.0f), UI_Grow(1.0f)) {
                            {
                                UI_ScopedBackgroundColor(EMPTY_COLOR);
                                UI_ScopedFlexDirection(UI_FlexDirection_Column);
                                UI_ScopedPadding({ 0.0f });
                                UI_WindowFull("Block2", {}, {}, UI_Grow(1.0f), UI_Grow(1.0f)) {
                                    if (thread_idx == 0) {
                                        UI_Text(string8_format(g_transient, "Main thread (%d)", thread_node->value_u32));
                                    }
                                    else {
                                        UI_Text(string8_format(g_transient, "Thread %d (%d)", thread_idx, thread_node->value_u32));
                                    }
                                    for (auto& guid : breadcrumb_guids) {
                                        Size delim_idx = cstr_find_last('|', guid);
                                        if (delim_idx != -1) {
                                            UI_Text(string8_format(g_transient, ">%s", guid + delim_idx + 1));
                                        }
                                    }
                                }
                            }

                            UI_ScopedPadding({ 0.0f });
                            UI_ScopedBackgroundColor(title_background_color);
                            UI_ScopedFlexDirection(UI_FlexDirection_Column);
                            ProfileNode* node = &debug_nodes[node_idx];
                            UI_WindowFull("Block3", {}, {}, UI_Grow(1.0f), UI_Grow(1.0f)) {
                                while (node->kind != PrintDebugEventType_Nil) {
                                    u64 hash = hash64(node->GUID);
                                    UI_ScopedBackgroundColor(global_color_palette[hash % Global_Color_Palette_Count]);

                                    u64 node_clock_end = node->clock_end;
                                    if (node_clock_end == 0) {
                                        node_clock_end = parent_node_clock_end;
                                    }
                                    u64 node_cycle_count = node_clock_end - node->clock_start;

                                    f32 node_start_faction = (f32)(node->clock_start - parent_node_clock_start) / parent_node_cycle_count;
                                    Assert(parent_node_cycle_count > node_cycle_count);
                                    f32 block_cycle_fraction = (f32)node_cycle_count / parent_node_cycle_count;

                                    f32 ms = full_frame_duration_ms * ((f32)node_cycle_count / frame_cycle_count);

                                    CString8 box_id = string8_format(g_transient, "%s_thread_idx_%d_profile_box_%d",
                                        node->GUID, thread_idx, block_idx);

                                    UI_PushStyleBorder(1.0f, vec4(0.1f, 0.1f, 0.1f, 1.0f));
                                    UI_Entity_Status box = UI_Box(box_id.data,                              //
                                        UI_PercentOfParent(block_cycle_fraction), UI_PercentOfParent(1.0f), //
                                        UI_RelativePercentOfParent(node_start_faction)                      //
                                    );
                                    UI_PopStyleBorder();
                                    if (box.click_released) {
                                        debug_state->current_inspecting_frame = previous_frame_idx;
                                        debug_state->thread_breadcrumbs[thread_idx].push(block_idx);
                                    }
                                    // TODO: Bug. Since tasks on the thread can change width or order each frame,
                                    // we might show hover data for the wrong event. I.e. we're lagging 1 frame behind
                                    // Will have to make it possible to add new elements after the size calculation is
                                    // done. And maybe mark hovered as last frame?
                                    if (box.hovered) {
                                        vec4 hover_background_color = vec4(0.0f, 0.0f, 0.0f, 0.863f);
                                        UI_ScopedPadding({ 5.0f });
                                        UI_ScopedBackgroundColor(hover_background_color);
                                        UI_ScopedZIndex(9000);
                                        UI_ScopedFlexDirection(UI_FlexDirection_Row);

                                        // TODO: Figure out how to move this window to the left if there is space. Some overflow?
                                        UI_Window("Hover window", UI_Fixed((f32)mouse->client_x + 5.0f),
                                            UI_Fixed((f32)mouse->client_y + 15.0f)) {
                                            UI_Text(node->GUID);
                                            UI_Text(string8_format(g_transient, "Fraction: %.2f", block_cycle_fraction));
                                            UI_Text(string8_format(g_transient, "%.2f ms", ms));
                                        }
                                    }
                                    block_idx++;
                                    node_idx = node->next_sib_idx;
                                    node = &debug_nodes[node_idx];
                                }
                            }
                        }
                        thread_node = &debug_nodes[thread_node->next_sib_idx];
                    }
                }
                UI_End();
            }

            BEGIN_BLOCK("generate_GUI_render_commands")
            RenderGroup ui_render_group = {};
            ui_render_group.push_buffer_size = 0;
            ui_render_group.max_push_buffer_size = MegaBytes(1);
            ui_render_group.push_buffer =
                allocate<u8>(*g_transient, ui_render_group.max_push_buffer_size, DoNotClearArenaParams());
            ui_render_group.sort_keys.init(g_transient, 2048);
            ui_render_group.sort_entries_offset.init(g_transient, 2048);
            auto* clear = PushRenderElement(&ui_render_group, RenderEntryClear, -1);
            clear->color = vec4(0.0f, 0.0f, 0.0, 0.0);

            UI_Generate_Render_Commands(&ui_render_group);
            END_BLOCK();

            BEGIN_BLOCK("gui_render");
            renderer->render(thread_context, true, &ui_render_group, state->handle_UI);
            END_BLOCK();
        }
    }

    // {
    //     TIMED_BLOCK("clear_background");
    //     RenderGroup background_group = {};
    //     background_group.push_buffer_size = 0;
    //     background_group.max_push_buffer_size = MegaBytes(1);
    //     background_group.push_buffer = allocate<u8>(*g_transient, background_group.max_push_buffer_size);
    //     background_group.sort_keys.init(g_transient, 1);
    //     background_group.sort_entries_offset.init(g_transient, 1);
    //     auto* clear = PushRenderElement(&background_group, RenderEntryClear, 0);
    //     clear->color = vec4(0.0f, 0.0f, 0.0, 1.0);
    //     renderer->render(thread_context, true, &background_group, state->handle_background);
    // }

    {
        TIMED_BLOCK("frame_buffers_apply");
        // u32 width = (u32)(sinf((f32)app_input->t) * ((f32)client_width / 2));
        // u32 height = (u32)(sinf((f32)app_input->t) * ((f32)client_height / 2));
        ivec2 window_dims = ivec2(client_width, client_height);
        ivec2 bottom_left = ivec2(0, 0);
        renderer->apply_framebuffer(thread_context, state->handle_3D, bottom_left, window_dims, FBK__Color);
        // renderer->apply_framebuffer(thread_context, state->handle_UI, bottom_left, window_dims, FBK__Color);
        ivec2 offset = ivec2(50, 50);
        ivec2 dims = ivec2(client_width / 4, client_height / 4);
        renderer->apply_framebuffer(thread_context, state->handle_3D, offset, dims, FBK__Shadow);
    }
}

ENGINE_LOAD(load) {
    initialize_core_lib();

    load(platform_api);

    assert(sizeof(EngineState) < Permanent_Memory_Block_Size);
    auto* state = (EngineState*)memory->permanent;
    state->transient.init(memory->transient, Transient_Memory_Block_Size);
    set_transient_arena(&state->transient);
    load(&state->task_system);
}

#ifdef HOMEMADE_DEBUG
#include "debug.cpp"
#else
DEBUG_FRAME_END(debug_frame_end) {
}
#endif
