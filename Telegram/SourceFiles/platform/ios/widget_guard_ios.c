#include "platform/ios/widget_guard_ios.h"

#include <dispatch/dispatch.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/uio.h>

#define TELE_STANDARD_ERROR 2
#define TELE_FOREVER ((int64_t)-1)

struct tele_semaphore {
	uint32_t count;
};

static const struct tele_widget_guard *Guard;

void tele_widget_guard_install(const struct tele_widget_guard *guard) {
	Guard = guard;
}

static int Refuse(void) {
	errno = EPERM;
	return -1;
}

static void *RefusePointer(void) {
	errno = EPERM;
	return NULL;
}

static uint32_t *WordOf(void *object) {
	return (uint32_t *)((char *)object + sizeof(long));
}

void *malloc(size_t size) {
	return Guard->allocate(size);
}

void *calloc(size_t count, size_t size) {
	return Guard->allocate_zeroed(count, size);
}

void *realloc(void *block, size_t size) {
	return Guard->reallocate(block, size);
}

int posix_memalign(void **result, size_t alignment, size_t size) {
	*result = Guard->allocate_aligned(alignment, size);
	return *result ? 0 : ENOMEM;
}

void free(void *block) {
	Guard->release(block);
}

int pthread_create(
		pthread_t *thread,
		const pthread_attr_t *attributes,
		void *(*routine)(void *),
		void *argument) {
	return Guard->start_thread(thread, attributes, routine, argument);
}

int pthread_join(pthread_t thread, void **result) {
	return Guard->join_thread(thread);
}

int pthread_detach(pthread_t thread) {
	return 0;
}

void _tlv_atexit(void (*callback)(void *), void *argument) {
	Guard->at_thread_exit(callback, argument);
}

int pthread_mutexattr_init(pthread_mutexattr_t *attributes) {
	return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attributes, int type) {
	return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attributes) {
	return 0;
}

int pthread_mutex_init(
		pthread_mutex_t *mutex,
		const pthread_mutexattr_t *attributes) {
	__atomic_store_n(WordOf(mutex), 0, __ATOMIC_RELEASE);
	return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex) {
	return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *mutex) {
	uint32_t free = 0;
	return __atomic_compare_exchange_n(
		WordOf(mutex),
		&free,
		1,
		0,
		__ATOMIC_ACQUIRE,
		__ATOMIC_RELAXED) ? 0 : EBUSY;
}

int pthread_mutex_lock(pthread_mutex_t *mutex) {
	if (pthread_mutex_trylock(mutex)) {
		uint32_t *word = WordOf(mutex);
		while (__atomic_exchange_n(word, 2, __ATOMIC_ACQUIRE)) {
			Guard->wait(word, 2, TELE_FOREVER);
		}
	}
	return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *mutex) {
	uint32_t *word = WordOf(mutex);
	if (__atomic_exchange_n(word, 0, __ATOMIC_RELEASE) == 2) {
		Guard->wake(word, 1);
	}
	return 0;
}

static int WaitCondition(
		pthread_cond_t *condition,
		pthread_mutex_t *mutex,
		int64_t nanoseconds) {
	uint32_t *word = WordOf(condition);
	const uint32_t value = __atomic_load_n(word, __ATOMIC_ACQUIRE);
	pthread_mutex_unlock(mutex);
	const int result = Guard->wait(word, value, nanoseconds);
	pthread_mutex_lock(mutex);
	return result;
}

int pthread_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex) {
	WaitCondition(condition, mutex, TELE_FOREVER);
	return 0;
}

int pthread_cond_timedwait_relative_np(
		pthread_cond_t *condition,
		pthread_mutex_t *mutex,
		const struct timespec *timeout) {
	int64_t nanoseconds = 0;
	if (__builtin_mul_overflow(timeout->tv_sec, NSEC_PER_SEC, &nanoseconds)
		|| __builtin_add_overflow(
			nanoseconds,
			timeout->tv_nsec,
			&nanoseconds)) {
		nanoseconds = INT64_MAX;
	}
	return WaitCondition(condition, mutex, nanoseconds);
}

int pthread_cond_signal(pthread_cond_t *condition) {
	uint32_t *word = WordOf(condition);
	__atomic_add_fetch(word, 1, __ATOMIC_RELEASE);
	Guard->wake(word, 1);
	return 0;
}

int pthread_cond_broadcast(pthread_cond_t *condition) {
	uint32_t *word = WordOf(condition);
	__atomic_add_fetch(word, 1, __ATOMIC_RELEASE);
	Guard->wake(word, INT32_MAX);
	return 0;
}

int pthread_cond_destroy(pthread_cond_t *condition) {
	return 0;
}

dispatch_semaphore_t dispatch_semaphore_create(intptr_t value) {
	struct tele_semaphore *result = malloc(sizeof(struct tele_semaphore));
	if (result) {
		result->count = (uint32_t)value;
	}
	return (dispatch_semaphore_t)result;
}

void dispatch_release(dispatch_object_t object) {
	free(object._ds);
}

dispatch_time_t dispatch_time(dispatch_time_t when, int64_t delta) {
	return (delta < 0 || delta == INT64_MAX)
		? DISPATCH_TIME_FOREVER
		: (dispatch_time_t)delta;
}

intptr_t dispatch_semaphore_signal(dispatch_semaphore_t semaphore) {
	uint32_t *count = &((struct tele_semaphore *)semaphore)->count;
	__atomic_add_fetch(count, 1, __ATOMIC_RELEASE);
	Guard->wake(count, 1);
	return 0;
}

intptr_t dispatch_semaphore_wait(
		dispatch_semaphore_t semaphore,
		dispatch_time_t timeout) {
	uint32_t *count = &((struct tele_semaphore *)semaphore)->count;
	const int64_t nanoseconds = (timeout == DISPATCH_TIME_FOREVER)
		? TELE_FOREVER
		: (int64_t)timeout;
	int expired = 0;
	while (1) {
		uint32_t value = __atomic_load_n(count, __ATOMIC_ACQUIRE);
		while (value) {
			if (__atomic_compare_exchange_n(
					count,
					&value,
					value - 1,
					0,
					__ATOMIC_ACQUIRE,
					__ATOMIC_ACQUIRE)) {
				return 0;
			}
		}
		if (expired) {
			return expired;
		}
		expired = Guard->wait(count, 0, nanoseconds);
	}
}

void abort(void) {
	Guard->stop();
	__builtin_trap();
}

ssize_t write(int descriptor, const void *bytes, size_t size) {
	if (descriptor != TELE_STANDARD_ERROR) {
		return Refuse();
	}
	Guard->report(bytes, size);
	return (ssize_t)size;
}

ssize_t writev(int descriptor, const struct iovec *parts, int count) {
	ssize_t result = 0;
	for (int i = 0; i != count; ++i) {
		const ssize_t written = write(
			descriptor,
			parts[i].iov_base,
			parts[i].iov_len);
		if (written < 0) {
			return written;
		}
		result += written;
	}
	return result;
}

char *getenv(const char *name) {
	return NULL;
}

int open(const char *path, int flags, ...) {
	return Refuse();
}

int close(int descriptor) {
	return Refuse();
}

char *getcwd(char *buffer, size_t size) {
	return RefusePointer();
}

int fstat(int descriptor, void *result) {
	return Refuse();
}

void *mmap(
		void *address,
		size_t size,
		int protection,
		int flags,
		int descriptor,
		off_t offset) {
	RefusePointer();
	return (void *)-1;
}

int munmap(void *address, size_t size) {
	return Refuse();
}

void *opendir(const char *path) {
	return RefusePointer();
}

int closedir(void *directory) {
	return Refuse();
}

int dirfd(void *directory) {
	return Refuse();
}

int readdir_r(void *directory, void *entry, void **result) {
	*result = NULL;
	return EPERM;
}

uint32_t _dyld_image_count(void) {
	return 0;
}

const void *_dyld_get_image_header(uint32_t index) {
	return NULL;
}

intptr_t _dyld_get_image_vmaddr_slide(uint32_t index) {
	return 0;
}

const char *_dyld_get_image_name(uint32_t index) {
	return NULL;
}

int CCRandomGenerateBytes(void *bytes, size_t size) {
	return Guard->random(bytes, size);
}
