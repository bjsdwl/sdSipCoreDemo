/* 示例用到的系统调用。类型和包内 libsd_os / sd_os.dll 一致，不包含网关头文件。 */
#ifndef SD_DEMO_OS_H
#define SD_DEMO_OS_H

#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef struct SdDemoThread {
  void *p;
  size_t x;
} osPthread;
typedef CRITICAL_SECTION osPthreadMutex;
typedef HANDLE ssem_t;
int ssem_init(ssem_t *sem, int pshared, unsigned int value);
int ssem_post(ssem_t *sem);
int ssem_destroy(ssem_t *sem);
#else
#include <pthread.h>
#include <semaphore.h>
typedef pthread_t osPthread;
typedef pthread_mutex_t osPthreadMutex;
typedef sem_t ssem_t;
#define ssem_init sem_init
#define ssem_post sem_post
#define ssem_destroy sem_destroy
#endif

int ssem_wait(ssem_t *sem);
int32_t osThreadCreate(osPthread *tid, const void *attr, void *(*start)(void *), void *arg);
int32_t osThreadJoin(osPthread thread, void **valuePtr);
int32_t osThreadMutexInit(osPthreadMutex *mutex, const void *attr);
int32_t osThreadMutexDestroy(osPthreadMutex *mutex);
int32_t osThreadMutexLock(osPthreadMutex *mutex);
int32_t osThreadMutexUnlock(osPthreadMutex *mutex);
void sdSleepMs(uint32_t msec);
typedef void (*sdStopHandler)(void);
int32_t sdInstallStopHandler(sdStopHandler handler);
int32_t osSetConsoleOutputUtf8(void);

#endif
