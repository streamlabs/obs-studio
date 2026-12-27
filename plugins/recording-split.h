/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <obs.h>
#include <util/dstr.h>
#include <util/platform.h>

#define RESOLVE_SPLIT_FILE_SIGNAL "void resolve_split_file(string proposed_file, bool allow_overwrite, out string resolved_file)"

static inline void find_available_recording_filename(struct dstr *path, bool space)
{
	if (!os_file_exists(path->array)) {
		return;
	}

	const char *ext = os_get_path_extension(path->array);
	if (!ext) {
		ext = path->array + path->len;
	}
	const size_t stem_length = ext - path->array;

	struct dstr candidate;
	dstr_init_copy_dstr(&candidate, path);
	for (int num = 2;; num++) {
		dstr_resize(&candidate, stem_length);
		dstr_catf(&candidate, space ? " (%d)" : "_%d", num);
		dstr_cat(&candidate, ext);
		if (!os_file_exists(candidate.array)) {
			break;
		}
	}
	dstr_move(path, &candidate);
}

static inline void select_split_filename(signal_handler_t *signals, struct dstr *path, bool space)
{
	calldata_t cd;
	calldata_init(&cd);
	calldata_set_string(&cd, "proposed_file", path->array);
	calldata_set_bool(&cd, "allow_overwrite", false);
	signal_handler_signal(signals, "resolve_split_file", &cd);
	const char *resolved = calldata_string(&cd, "resolved_file");
	if (resolved && *resolved) {
		dstr_copy(path, resolved);
	} else {
		find_available_recording_filename(path, space);
	}
	calldata_free(&cd);
}
