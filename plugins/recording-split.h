/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <obs.h>
#include <util/dstr.h>

#define RESOLVE_SPLIT_FILE_SIGNAL "void resolve_split_file(string proposed_file, bool allow_overwrite, out string resolved_file)"

static inline bool resolve_split_filename(obs_output_t *output, struct dstr *path, bool allow_overwrite)
{
	calldata_t cd = {0};
	calldata_set_string(&cd, "proposed_file", path->array);
	calldata_set_bool(&cd, "allow_overwrite", allow_overwrite);
	signal_handler_signal(obs_output_get_signal_handler(output), "resolve_split_file", &cd);
	const char *resolved = calldata_string(&cd, "resolved_file");
	bool supplied = resolved && *resolved;
	if (supplied) {
		dstr_copy(path, resolved);
	}
	calldata_free(&cd);
	return supplied;
}
