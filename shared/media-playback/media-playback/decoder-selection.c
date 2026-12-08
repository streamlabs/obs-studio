#include "decode.h"
#include <util/base.h>

int mp_open_decoder(struct mp_decode *d, bool hw, int (*try_open)(struct mp_decode *, bool))
{
	int ret = try_open(d, hw);

#ifdef _WIN32
	const AVCodec *preferred = d->codec;
	if (ret >= 0 || ret == AVERROR(ENOMEM) || preferred->id != AV_CODEC_ID_HEVC)
		return ret;

	void *iter = NULL;
	const AVCodec *candidate;
	while ((candidate = av_codec_iterate(&iter))) {
		if (candidate == preferred || candidate->id != preferred->id || !av_codec_is_decoder(candidate))
			continue;

		blog(LOG_INFO, "MP: Failed to open '%s' (%s), trying '%s'", d->codec->name, av_err2str(ret),
		     candidate->name);
		d->codec = candidate;
		ret = try_open(d, hw);
		if (ret >= 0 || ret == AVERROR(ENOMEM))
			break;
	}
#endif

	return ret;
}
