/*
 * almighty_kale - 1:1 C port of the Glorious Merchant mod
 * (https://github.com/ThomasJClark/elden-ring-glorious-merchant, MIT).
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "talkscript.h"
#include "talkscript_utils.h"
#include "shops.h"
#include "main.h"

#include <er_param/er_param_api.h>
#include <er_param/from/ezstate.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

extern const er_param_api_t *ak_param_api;

typedef void (*ak_ezstate_enter_state_t)(er_ezstate_state_t *, er_ezstate_machine_impl_t *, void *);
static ak_ezstate_enter_state_t ak_orig_ezstate_enter_state = NULL;

static void ak_ezstate_enter_state_detour(er_ezstate_state_t *state, er_ezstate_machine_impl_t *machine, void *unk) {
    if (state == machine->state_group->initial_state) {
        if (ak_patch_states(machine->state_group)) {
            ak_main_menu_return_transition.target_state = state;
        }
    }
    ak_set_shop_open(false);
    ak_orig_ezstate_enter_state(state, machine, unk);
}

void ak_setup_talkscript(void) {
    void *p = ak_param_api->get_ezstate_enter_state();
    if (!p || !ak_talkscript_utils_init(ak_mod_shops_array())) return;
    do_hook(p, (void *)ak_ezstate_enter_state_detour, (void **)&ak_orig_ezstate_enter_state);
}

void ak_unhook_talkscript(void) {
    void *p = ak_param_api->get_ezstate_enter_state();
    if (p) do_unhook(p);
    ak_orig_ezstate_enter_state = NULL;
    ak_talkscript_utils_uninit();
}
