/*
 * almighty_kale - 1:1 C port of the Glorious Merchant mod
 * (https://github.com/ThomasJClark/elden-ring-glorious-merchant, MIT).
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 *
 * C11 port of ermerchant_talkscript_utils.hpp. Builds the modded ESD state
 * trees (browse inventory / cut content submenus, gesture unlock states) that
 * are patched into Kales dialogue tree.
 */

#pragma once

#include <er_param/from/ezstate.h>
#include <er_param/from/talk_commands.h>
#include <er_param/from/messages.h>
#include "messages.h"
#include "shops.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Parse an ESD expression containing only a 1 or 4 byte integer.
 * arg.data is the byte buffer, arg.count its length. */
int ak_get_int_value(er_ezstate_arg_t arg);

extern er_ezstate_transition_t ak_main_menu_return_transition;
extern er_ezstate_state_t ak_browse_inventory_state;
extern er_ezstate_state_t ak_browse_cut_content_state;

bool ak_patch_states(er_ezstate_state_group_t *group);
bool ak_talkscript_utils_init(const ak_shop_t shops[AK_SHOP_COUNT]);
void ak_talkscript_utils_uninit(void);

#ifdef __cplusplus
}
#endif
