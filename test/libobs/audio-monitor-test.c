#include <obs-internal.h>

bool test_source_active_for_monitoring(const obs_source_t *source)
{
	return source_active_for_monitoring(source);
}
