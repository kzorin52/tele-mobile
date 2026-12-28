#pragma once

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct tele_widget_guard {
	void *(*allocate)(size_t size);
	void *(*allocate_zeroed)(size_t count, size_t size);
	void *(*allocate_aligned)(size_t alignment, size_t size);
	void *(*reallocate)(void *block, size_t size);
	void (*release)(void *block);
	int (*start_thread)(
		pthread_t *thread,
		const pthread_attr_t *attributes,
		void *(*routine)(void *),
		void *argument);
	int (*join_thread)(pthread_t thread);
	void (*at_thread_exit)(void (*callback)(void *), void *argument);
	int (*wait)(const uint32_t *address, uint32_t value, int64_t nanoseconds);
	void (*wake)(const uint32_t *address, int count);
	int (*random)(void *bytes, size_t size);
	void (*report)(const void *bytes, size_t size);
	void (*stop)(void);
};

void tele_widget_guard_install(const struct tele_widget_guard *guard);

#ifdef __cplusplus
}
#endif
