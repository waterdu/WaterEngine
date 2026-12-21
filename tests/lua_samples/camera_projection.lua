local function close(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-5)
end

local lens = { eye = {0, 0, 0}, target = {0, 0, -1}, fov = 90 }

function on_runner_update(_, _input)
    assert(engine.view_projection_version() == 1)

    local p, err = engine.world_to_view(lens, 0, 0, -1)
    assert(p and err == nil, "world_to_view should succeed")
    assert(close(p.x, 640) and close(p.y, 360) and close(p.depth, 1) and p.visible == true)

    local side = engine.world_to_view(lens, 1, 0, -1)
    assert(side and close(side.x, 1000) and close(side.y, 360))

    local behind = engine.world_to_view(lens, 0, 0, 1)
    assert(behind and behind.visible == false and behind.depth < 0)

    local ray, ray_err = engine.screen_ray(lens, 0.5, 0.5, 16 / 9)
    assert(ray and ray_err == nil)
    assert(close(ray.dx, 0) and close(ray.dy, 0) and close(ray.dz, -1))
    assert(close(ray.ox, 0) and close(ray.oy, 0) and close(ray.oz, 0))

    local corner = engine.screen_ray(lens, 0, 0, 16 / 9)
    assert(corner and corner.dx < 0 and corner.dy > 0 and corner.dz < 0)

    local down = { eye = {0, 2, 0}, target = {0, 0, -2}, fov = 90, aspect = 16 / 9 }
    local hit, hit_err = engine.view_to_plane(down, 0.5, 0.5, 0)
    assert(hit and hit_err == nil)
    assert(close(hit.x, 0) and close(hit.z, -2) and close(hit.y, 0) and close(hit.depth, math.sqrt(8)))

    local nil_hit, parallel = engine.view_to_plane({ eye = {0, 2, 0}, target = {0, 2, -1}, fov = 90 }, 0.5, 0.5, 0, 16 / 9)
    assert(nil_hit == nil and parallel == "parallel_to_plane")

    local _, behind_err = engine.view_to_plane(down, 0.5, 0.5, 10)
    assert(behind_err == "behind_camera")

    local b1, e1 = engine.world_to_view({ eye = {0, 0, 0}, target = {0, 0, 0}, fov = 60 }, 0, 0, -1)
    assert(b1 == nil and e1 == "degenerate_lens")
    local b2, e2 = engine.world_to_view(lens, 0 / 0, 0, 0)
    assert(b2 == nil and e2 == "invalid_point")
    local r3, e3 = engine.screen_ray(lens, 1.5, 0.5, 16 / 9)
    assert(r3 == nil and e3 == "invalid_view_point")
    local r4, e4 = engine.screen_ray(lens, 0.5, 0.5)
    assert(r4 == nil and e4 == "invalid_aspect")
    local b5, e5 = engine.world_to_view({ eye = {0, 0, 0}, target = {0, 0, -1}, fov = 60, extra = 1 }, 0, 0, -1)
    assert(b5 == nil and e5 == "invalid_camera")
    local b6, e6 = engine.world_to_view({ eye = {0, 0, 0}, target = {0, 0, -1}, fov = 200 }, 0, 0, -1)
    assert(b6 == nil and e6 == "invalid_camera")

    local bad = pcall(function() p[1] = 1 end)
    assert(bad, "returned tables should be writable plain tables")
end