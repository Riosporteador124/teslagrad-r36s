/* Read SDL controller state without consuming the game's events.
 * Starts hidden on every launch. R3 (button 8) is unused in Teslagrad
 * and toggles the measured FPS overlay without opening the SELECT map. */
static int port_fps_visible(void) {
    static void *sdl, *controller;
    static void *(*open_controller)(int);
    static unsigned char (*read_button)(void *, int);
    static int held, visible;
    static time_t last_attempt;
    if (!controller && time(NULL) != last_attempt) {
        last_attempt = time(NULL);
        if (!sdl) {
            sdl = dlopen("libSDL2-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
            if (sdl) {
                open_controller = dlsym(sdl, "SDL_GameControllerOpen");
                read_button = dlsym(sdl, "SDL_GameControllerGetButton");
            }
        }
        if (open_controller && read_button) controller = open_controller(0);
    }
    int down = controller && read_button(controller, 8);
    if (down && !held) visible = !visible;
    held = down;
    return visible;
}
