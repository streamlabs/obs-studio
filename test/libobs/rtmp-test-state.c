#include "../../plugins/obs-outputs/rtmp-stream.h"

bool test_rtmp_connecting(obs_output_t *output)
{
	struct rtmp_stream *stream = obs_obj_get_data(output);
	return os_atomic_load_bool(&stream->connecting);
}

bool test_rtmp_has_default_bitrates(obs_output_t *output, long primary, long secondary)
{
	struct rtmp_stream *stream = obs_obj_get_data(output);
	if (!stream->dbr_enabled || stream->dbr_interpolation_table.num != 2)
		return false;

	const long expected[MAX_OUTPUT_VIDEO_ENCODERS] = {primary, secondary};
	for (size_t i = 0; i < MAX_OUTPUT_VIDEO_ENCODERS; ++i) {
		if (stream->dbr_interpolation_table.array[0].bitrates[i] != 0 ||
		    stream->dbr_interpolation_table.array[1].bitrates[i] != expected[i])
			return false;
	}
	return true;
}
