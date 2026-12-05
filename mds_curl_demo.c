/*
 * mds_curl_demo.c - How to use the MDS_CURL module.
 *
 * DEMO ONLY: DemoPropertyRequest below is an invented stand-in for your
 * proprietary "curl_user_struct". In your code, the adapter callbacks read
 * and write your real structure instead.
 *
 * Shows:
 *    1. Initialization with configuration (CA bundle, logging)
 *    2. Direct synchronous call: MDS_CURL_CollectionStart (XML)
 *    3. Adapter call: MDS_CURL_AdapterCollect (PNG, zero-copy body)
 *    4. 16 application threads collecting at the same time
 *    5. Authentication request + dependent requests
 *    6. Submit + cancel from another thread
 *    7. Statistics (debug build only) and shutdown
 *
 * Build (release):  gcc -std=gnu11 -O2 -DNDEBUG -Iinclude -Isrc src/mds_curl_core.c src/mds_curl_queue.c src/mds_curl_network.c src/mds_curl_statistics.c src/mds_curl_adapter.c examples/mds_curl_demo.c -lcurl -lpthread -o mds_demo
 * Build (debug):    gcc -std=gnu11 -O1 -g       -Iinclude -Isrc src/mds_curl_core.c src/mds_curl_queue.c src/mds_curl_network.c src/mds_curl_statistics.c src/mds_curl_adapter.c examples/mds_curl_demo.c -lcurl -lpthread -o mds_demo
 * Run:              ./mds_demo http://your-mds-server:port
 *    The demo requests <base>/xml, <base>/png, <base>/auth/ok and <base>/needauth.
 *    Change the paths to your real MDS resources.
 */
#include "mds_curl.h"
#include "mds_curl_adapter.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEMO_THREAD_COUNT 16
#define DEMO_REQUESTS_PER_THREAD 20

static const char *demoBaseUrl;

/* ------------------------------------------------------------------ */
/* 0. Log sink: the module calls this for errors and (debug) reports.  */
/* ------------------------------------------------------------------ */
static void DemoLog(void *logContext, MDS_CURL_LogLevel logLevel, const char *logLine)
{
   (void)logContext;
   printf("[LOG %d] %s\n", (int)logLevel, logLine);
}

/* Authorization header for requests that depend on domain 1. In your code
   this returns the token your property implementation already holds. */
static int DemoAuthenticationHeader(void *providerContext, unsigned int authenticationDomainIdentifier,
   char *headerLine, size_t headerLineCapacity)
{
   (void)providerContext;
   (void)authenticationDomainIdentifier;
   snprintf(headerLine, headerLineCapacity, "Authorization: Bearer DEMO-TOKEN");
   return 0;
}

/* ------------------------------------------------------------------ */
/* Stand-in for the proprietary request structure (DEMO ONLY).         */
/* ------------------------------------------------------------------ */
typedef struct DemoPropertyRequest
{
   char requestUrl[256];
   const char *headerLines[2];
   const char *caBundlePath;
   int isPng;
   /* results written by deliverResponse */
   unsigned char *responseBody;
   size_t responseBodySize;
   long httpStatusCode;
   int collectionFailed;
} DemoPropertyRequest;

/* Adapter callback 1: proprietary structure -> MDS_CURL request. */
static int DemoFillRequest(void *propertyRequest, MDS_CURL_CollectionRequest *collectionRequest)
{
   DemoPropertyRequest *demoRequest = (DemoPropertyRequest *)propertyRequest;

   collectionRequest->requestUrl = demoRequest->requestUrl;
   collectionRequest->httpMethod = MDS_CURL_HTTP_METHOD_GET;
   collectionRequest->requestHeaders = demoRequest->headerLines;
   collectionRequest->requestHeaderCount = 2u;
   collectionRequest->caBundlePath = demoRequest->caBundlePath;        /* NULL = configuration default */
   collectionRequest->expectedContentType = (0 != demoRequest->isPng) ? MDS_CURL_CONTENT_TYPE_PNG : MDS_CURL_CONTENT_TYPE_XML;
   return 0;
}

/* Adapter callback 3: MDS_CURL response -> proprietary structure. */
static int DemoDeliverResponse(void *propertyRequest, MDS_CURL_CollectionResponse *collectionResponse)
{
   DemoPropertyRequest *demoRequest = (DemoPropertyRequest *)propertyRequest;

   demoRequest->httpStatusCode = collectionResponse->httpStatusCode;
   demoRequest->collectionFailed = (MDS_CURL_REQUEST_STATE_COMPLETED != collectionResponse->finalState) ? 1 : 0;
   /* Zero-copy: take the body; the demo frees it later with free(). */
   demoRequest->responseBody = collectionResponse->responseBody;
   demoRequest->responseBodySize = collectionResponse->responseBodySize;
   collectionResponse->responseBody = NULL;
   if (0 != demoRequest->collectionFailed)
   {
      printf("   adapter: request failed: %s (%s)\n", MDS_CURL_ResultName(collectionResponse->result), collectionResponse->errorMessage);
   }
   return 0;
}

static const MDS_CURL_AdapterOperations demoAdapterOperations =
{
   DemoFillRequest,       /* fillRequest */
   NULL,                  /* releaseRequest: nothing allocated in fillRequest */
   DemoDeliverResponse    /* deliverResponse */
};

/* ------------------------------------------------------------------ */
/* 4. Application thread: many collections, each one synchronous.      */
/* ------------------------------------------------------------------ */
static void *DemoApplicationThread(void *threadArgument)
{
   long threadIndex = (long)threadArgument;
   int requestIndex;
   int successCount = 0;
   DemoPropertyRequest demoRequest;

   for (requestIndex = 0; DEMO_REQUESTS_PER_THREAD > requestIndex; requestIndex++)
   {
      memset(&demoRequest, 0, sizeof(demoRequest));
      demoRequest.isPng = (0 == (requestIndex % 2)) ? 1 : 0;
      snprintf(demoRequest.requestUrl, sizeof(demoRequest.requestUrl), "%s/%s", demoBaseUrl, (0 != demoRequest.isPng) ? "png" : "xml");
      demoRequest.headerLines[0] = "Accept: */*";
      demoRequest.headerLines[1] = "X-Demo-Thread: yes";

      if ((MDS_CURL_SUCCESS == MDS_CURL_AdapterCollect(&demoAdapterOperations, &demoRequest)) && (200 == demoRequest.httpStatusCode))
      {
         successCount++;
      }
      free(demoRequest.responseBody);                    /* we took ownership in DemoDeliverResponse */
   }
   printf("   thread %2ld: %d/%d OK\n", threadIndex, successCount, DEMO_REQUESTS_PER_THREAD);
   return NULL;
}

static void *DemoCancelThread(void *threadArgument)
{
   uint64_t requestIdentifier = *(uint64_t *)threadArgument;

   usleep(100000);
   printf("   cancel thread: MDS_CURL_CollectionCancel(%llu) -> %s\n", (unsigned long long)requestIdentifier,
      MDS_CURL_ResultName(MDS_CURL_CollectionCancel(requestIdentifier)));
   return NULL;
}

int main(int argumentCount, char **argumentValues)
{
   MDS_CURL_Configuration configuration;
   MDS_CURL_EnvironmentInformation environmentInformation;
   MDS_CURL_CollectionRequest collectionRequest;
   MDS_CURL_CollectionResponse *collectionResponse = NULL;
   DemoPropertyRequest demoRequest;
   pthread_t applicationThreads[DEMO_THREAD_COUNT];
   pthread_t cancelThread;
   uint64_t requestIdentifier;
   char requestUrl[256];
   long threadIndex;
   int collectionResult;

   if (2 > argumentCount)
   {
      printf("usage: %s <base-url>   e.g. %s https://mds.example.invalid\n", argumentValues[0], argumentValues[0]);
      return 1;
   }
   demoBaseUrl = argumentValues[1];

   /* ---------------------------------------------------------------- 1 */
   printf("1. Initialize\n");
   MDS_CURL_GetEnvironmentInformation(&environmentInformation);
   printf("   libcurl %s, TLS %s, resolver %s, HTTP/2 %d, statistics build %d\n",
      environmentInformation.runtimeLibcurlVersion, environmentInformation.tlsBackend,
      environmentInformation.resolverBackend, environmentInformation.http2Supported, MDS_CURL_StatisticsIsEnabled());

   MDS_CURL_ConfigurationGetDefaults(&configuration);
   configuration.maximumActiveTransfers = 16u;
   configuration.maximumQueueCapacity = 256u;
   configuration.requestDeadlineMilliseconds = 30000u;
   configuration.defaultCaBundlePath = NULL;             /* e.g. "/etc/ssl/certs/ca-certificates.crt" */
   configuration.logFunction = DemoLog;
   configuration.logLevel = MDS_CURL_LOG_LEVEL_INFO;
   configuration.authenticationHeaderProvider = DemoAuthenticationHeader;
   configuration.perRequestReportEnabled = 0;            /* debug build: 1 prints a [NETCOLL] line per URL */
   collectionResult = MDS_CURL_InitializeWithConfiguration(&configuration);
   if (MDS_CURL_SUCCESS != collectionResult)
   {
      printf("   initialization failed: %s\n", MDS_CURL_ResultName(collectionResult));
      return 1;
   }

   /* ---------------------------------------------------------------- 2 */
   printf("2. Direct synchronous call (XML)\n");
   memset(&collectionRequest, 0, sizeof(collectionRequest));
   snprintf(requestUrl, sizeof(requestUrl), "%s/xml", demoBaseUrl);
   collectionRequest.requestUrl = requestUrl;
   collectionRequest.expectedContentType = MDS_CURL_CONTENT_TYPE_XML;
   collectionResult = MDS_CURL_CollectionStart(&collectionRequest, &collectionResponse);
   if (NULL != collectionResponse)
   {
      printf("   result=%s state=%s http=%ld bytes=%zu content-type=%s\n", MDS_CURL_ResultName(collectionResult),
         MDS_CURL_RequestStateName(collectionResponse->finalState), collectionResponse->httpStatusCode,
         collectionResponse->responseBodySize, collectionResponse->contentType);
      if ((MDS_CURL_SUCCESS == collectionResult) && (NULL != collectionResponse->responseBody))
      {
         printf("   first bytes: %.40s...\n", (const char *)collectionResponse->responseBody);   /* XML is NUL terminated */
      }
   }
   else
   {
      printf("   not accepted: %s\n", MDS_CURL_ResultName(collectionResult));
   }
   MDS_CURL_CollectionResponseDestroy(collectionResponse);  /* always, also after failures */
   collectionResponse = NULL;

   /* ---------------------------------------------------------------- 3 */
   printf("3. Adapter call (PNG, zero-copy)\n");
   memset(&demoRequest, 0, sizeof(demoRequest));
   snprintf(demoRequest.requestUrl, sizeof(demoRequest.requestUrl), "%s/png", demoBaseUrl);
   demoRequest.headerLines[0] = "Accept: image/png";
   demoRequest.headerLines[1] = "X-Demo: adapter";
   demoRequest.isPng = 1;
   collectionResult = MDS_CURL_AdapterCollect(&demoAdapterOperations, &demoRequest);
   printf("   result=%s http=%ld png bytes=%zu signature=%s\n", MDS_CURL_ResultName(collectionResult), demoRequest.httpStatusCode,
      demoRequest.responseBodySize,
      ((8u <= demoRequest.responseBodySize) && (0 == memcmp(demoRequest.responseBody, "\x89PNG\r\n\x1a\n", 8u))) ? "PNG" : "not PNG");
   free(demoRequest.responseBody);

   /* ---------------------------------------------------------------- 4 */
   printf("4. %d application threads x %d requests\n", DEMO_THREAD_COUNT, DEMO_REQUESTS_PER_THREAD);
   for (threadIndex = 0; DEMO_THREAD_COUNT > threadIndex; threadIndex++)
   {
      pthread_create(&applicationThreads[threadIndex], NULL, DemoApplicationThread, (void *)threadIndex);
   }
   for (threadIndex = 0; DEMO_THREAD_COUNT > threadIndex; threadIndex++)
   {
      pthread_join(applicationThreads[threadIndex], NULL);
   }

   /* ---------------------------------------------------------------- 5 */
   printf("5. Authentication dependency (domain 1)\n");
   memset(&collectionRequest, 0, sizeof(collectionRequest));
   snprintf(requestUrl, sizeof(requestUrl), "%s/needauth", demoBaseUrl);
   collectionRequest.requestUrl = requestUrl;
   collectionRequest.authenticationDomainIdentifier = 1u;      /* waits until domain 1 is VALID */
   MDS_CURL_CollectionSubmit(&collectionRequest, &requestIdentifier);
   {
      MDS_CURL_RequestState requestState;
      MDS_CURL_PendingReason pendingReason;
      usleep(50000);
      MDS_CURL_CollectionGetState(requestIdentifier, &requestState, &pendingReason);
      printf("   dependent request: state=%s reason=%s\n", MDS_CURL_RequestStateName(requestState), MDS_CURL_PendingReasonName(pendingReason));
   }
   memset(&collectionRequest, 0, sizeof(collectionRequest));
   snprintf(requestUrl, sizeof(requestUrl), "%s/auth/ok", demoBaseUrl);
   collectionRequest.requestUrl = requestUrl;
   collectionRequest.requestRole = MDS_CURL_REQUEST_ROLE_AUTHENTICATION;
   collectionRequest.authenticationDomainIdentifier = 1u;
   collectionResult = MDS_CURL_CollectionStart(&collectionRequest, &collectionResponse);
   printf("   authentication request: %s http=%ld\n", MDS_CURL_ResultName(collectionResult),
      (NULL != collectionResponse) ? collectionResponse->httpStatusCode : 0L);
   MDS_CURL_CollectionResponseDestroy(collectionResponse);
   collectionResult = MDS_CURL_CollectionWait(requestIdentifier, &collectionResponse);
   printf("   dependent request:     %s http=%ld (sent with Authorization header)\n", MDS_CURL_ResultName(collectionResult),
      (NULL != collectionResponse) ? collectionResponse->httpStatusCode : 0L);
   MDS_CURL_CollectionResponseDestroy(collectionResponse);
   /* If your property code authenticates by itself, call instead:
      MDS_CURL_AuthenticationSetState(1u, MDS_CURL_AUTHENTICATION_STATE_VALID); */

   /* ---------------------------------------------------------------- 6 */
   printf("6. Submit + cancel from another thread\n");
   memset(&collectionRequest, 0, sizeof(collectionRequest));
   snprintf(requestUrl, sizeof(requestUrl), "%s/slow", demoBaseUrl);
   collectionRequest.requestUrl = requestUrl;
   MDS_CURL_CollectionSubmit(&collectionRequest, &requestIdentifier);
   pthread_create(&cancelThread, NULL, DemoCancelThread, &requestIdentifier);
   collectionResult = MDS_CURL_CollectionWait(requestIdentifier, &collectionResponse);
   pthread_join(cancelThread, NULL);
   printf("   wait returned %s, final state %s\n", MDS_CURL_ResultName(collectionResult),
      (NULL != collectionResponse) ? MDS_CURL_RequestStateName(collectionResponse->finalState) : "NA");
   MDS_CURL_CollectionResponseDestroy(collectionResponse);

   /* ---------------------------------------------------------------- 7 */
   printf("7. Statistics and shutdown\n");
   if (0 != MDS_CURL_StatisticsIsEnabled())
   {
      MDS_CURL_OverallStatistics *overallStatistics = (MDS_CURL_OverallStatistics *)malloc(sizeof(MDS_CURL_OverallStatistics));
      if ((NULL != overallStatistics) && (MDS_CURL_SUCCESS == MDS_CURL_StatisticsGetOverallSnapshot(overallStatistics)))
      {
         printf("   accepted=%llu completed=%llu failed=%llu cancelled=%llu timed_out=%llu unresolved=%llu peak_active=%llu reused_connections=%llu\n",
            (unsigned long long)overallStatistics->totalAccepted, (unsigned long long)overallStatistics->totalCompleted,
            (unsigned long long)overallStatistics->totalFailed, (unsigned long long)overallStatistics->totalCancelled,
            (unsigned long long)overallStatistics->totalTimedOut, (unsigned long long)overallStatistics->currentUnresolved,
            (unsigned long long)overallStatistics->peakActive, (unsigned long long)overallStatistics->reusedConnectionTransfers);
      }
      free(overallStatistics);
   }
   else
   {
      printf("   release build: statistics compiled out (MDS_CURL_ERROR_NOT_SUPPORTED)\n");
   }
   MDS_CURL_Shutdown();   /* debug build prints [NETSTATIC] and [NETOVERALL] here */
   printf("done\n");
   return 0;
}
