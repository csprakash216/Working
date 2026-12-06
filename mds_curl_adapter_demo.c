/*
 * mds_curl_adapter_demo.c - How the existing property code uses the
 * adapter: MDS_CURL_AdapterCollect (one URI) and MDS_CURL_AdapterCollectList
 * (one or many URIs in ONE call), from 16 threads at the same time.
 *
 * DEMO ONLY: DemoPropertyRequest is an invented stand-in for your
 * proprietary "curl_user_struct". Replace the three adapter callbacks'
 * bodies with the mapping to your real structure (see the mapping table in
 * mds_curl_adapter.h). Nothing else changes.
 *
 * What it shows
 *    A. Adapter callbacks (fill / release / deliver, zero-copy body)
 *    B. One URI:            MDS_CURL_AdapterCollect(&operations, &request)
 *    C. Many URIs, 1 call:  MDS_CURL_AdapterCollectList(&operations, list, count, results)
 *    D. 16 threads at once: 8 threads call single URIs, 8 threads call lists
 *    E. HIGH priority UI request while background lists are running
 *
 * Build (release, production):
 *    gcc -std=gnu11 -O2 -DNDEBUG -Iinclude -Isrc src/mds_curl_core.c src/mds_curl_queue.c
 *        src/mds_curl_network.c src/mds_curl_statistics.c src/mds_curl_adapter.c
 *        examples/mds_curl_adapter_demo.c -lcurl -lpthread -o mds_adapter_demo
 * Run:
 *    ./mds_adapter_demo http://your-mds-server:port
 *    (requests <base>/xml and <base>/png - change to your MDS resources)
 */
#include "mds_curl.h"
#include "mds_curl_adapter.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEMO_THREAD_COUNT 16
#define DEMO_URIS_PER_LIST 20
#define DEMO_SINGLE_CALLS_PER_THREAD 5

static const char *demoBaseUrl;

/* =================================================================== A ===
   Stand-in for the proprietary request structure (DEMO ONLY). */
typedef struct DemoPropertyRequest
{
   /* input, as the property code already has it */
   char requestUrl[256];
   int isPng;
   int isUiVisible;                      /* the screen the user is opening */
   /* built by fillRequest, freed by releaseRequest */
   const char **headerArray;
   /* output, written by deliverResponse */
   unsigned char *responseBody;          /* owned by the property code after delivery (free()) */
   size_t responseBodySize;
   long httpStatusCode;
   int resultCode;
} DemoPropertyRequest;

/* fillRequest: proprietary structure -> MDS_CURL request. Runs on the
   calling thread. Pointers must stay valid until releaseRequest. */
static int DemoFillRequest(void *propertyRequest, MDS_CURL_CollectionRequest *collectionRequest)
{
   DemoPropertyRequest *demoRequest = (DemoPropertyRequest *)propertyRequest;

   demoRequest->headerArray = (const char **)malloc(2u * sizeof(const char *));
   if (NULL == demoRequest->headerArray)
   {
      return 1;                                          /* this entry fails with INVALID_ARGUMENT */
   }
   demoRequest->headerArray[0] = (0 != demoRequest->isPng) ? "Accept: image/png" : "Accept: application/xml";
   demoRequest->headerArray[1] = "X-Client: stb";

   collectionRequest->requestUrl = demoRequest->requestUrl;
   collectionRequest->httpMethod = MDS_CURL_HTTP_METHOD_GET;
   collectionRequest->requestHeaders = demoRequest->headerArray;
   collectionRequest->requestHeaderCount = 2u;
   collectionRequest->expectedContentType = (0 != demoRequest->isPng) ? MDS_CURL_CONTENT_TYPE_PNG : MDS_CURL_CONTENT_TYPE_XML;
   collectionRequest->requestPriority = (0 != demoRequest->isUiVisible) ? MDS_CURL_REQUEST_PRIORITY_HIGH : MDS_CURL_REQUEST_PRIORITY_NORMAL;
   /* collectionRequest->caBundlePath, clientCertificatePath, ... from your struct */
   return 0;
}

/* releaseRequest: free what fillRequest allocated (the module already
   copied the request). */
static void DemoReleaseRequest(void *propertyRequest, MDS_CURL_CollectionRequest *collectionRequest)
{
   DemoPropertyRequest *demoRequest = (DemoPropertyRequest *)propertyRequest;

   (void)collectionRequest;
   free(demoRequest->headerArray);
   demoRequest->headerArray = NULL;
}

/* deliverResponse: MDS_CURL response -> proprietary structure. Called once
   per URI, on the calling thread, for successes and failures. */
static int DemoDeliverResponse(void *propertyRequest, MDS_CURL_CollectionResponse *collectionResponse)
{
   DemoPropertyRequest *demoRequest = (DemoPropertyRequest *)propertyRequest;

   demoRequest->httpStatusCode = collectionResponse->httpStatusCode;
   demoRequest->resultCode = (int)collectionResponse->result;
   /* Zero-copy: take the body. The body is binary safe; use the size. */
   demoRequest->responseBody = collectionResponse->responseBody;
   demoRequest->responseBodySize = collectionResponse->responseBodySize;
   collectionResponse->responseBody = NULL;
   /* If the property code has its own write callback, call it here:
      existingWriteCallback(demoRequest->responseBody, 1, demoRequest->responseBodySize, ...); */
   return 0;
}

static const MDS_CURL_AdapterOperations demoAdapterOperations =
{
   DemoFillRequest,
   DemoReleaseRequest,
   DemoDeliverResponse
};

/* ------------------------------------------------------------ helpers --- */

static double DemoSeconds(void)
{
   struct timespec currentTime;

   clock_gettime(CLOCK_MONOTONIC, &currentTime);
   return (double)currentTime.tv_sec + ((double)currentTime.tv_nsec / 1e9);
}

static void DemoPrepare(DemoPropertyRequest *demoRequest, int isPng, int isUiVisible)
{
   memset(demoRequest, 0, sizeof(*demoRequest));
   demoRequest->isPng = isPng;
   demoRequest->isUiVisible = isUiVisible;
   snprintf(demoRequest->requestUrl, sizeof(demoRequest->requestUrl), "%s/%s", demoBaseUrl, (0 != isPng) ? "png" : "xml");
}

/* =================================================================== D ===
   Thread type 1: one URI per call. */
static void *DemoSingleUriThread(void *threadArgument)
{
   long threadIndex = (long)threadArgument;
   DemoPropertyRequest demoRequest;
   int callIndex;
   int successCount = 0;
   int collectionResult;

   for (callIndex = 0; DEMO_SINGLE_CALLS_PER_THREAD > callIndex; callIndex++)
   {
      DemoPrepare(&demoRequest, (int)(callIndex % 2), 0);
      collectionResult = MDS_CURL_AdapterCollect(&demoAdapterOperations, &demoRequest);
      if ((MDS_CURL_SUCCESS == collectionResult) && (200 == demoRequest.httpStatusCode))
      {
         successCount++;
      }
      free(demoRequest.responseBody);
   }
   printf("   thread %2ld  single URI x%d   : %d OK\n", threadIndex, DEMO_SINGLE_CALLS_PER_THREAD, successCount);
   return NULL;
}

/* Thread type 2: many URIs in ONE call. */
static void *DemoUriListThread(void *threadArgument)
{
   long threadIndex = (long)threadArgument;
   DemoPropertyRequest demoRequests[DEMO_URIS_PER_LIST];
   void *requestPointers[DEMO_URIS_PER_LIST];
   int requestResults[DEMO_URIS_PER_LIST];
   int requestIndex;
   int successCount = 0;
   int listResult;
   double startTime;

   for (requestIndex = 0; DEMO_URIS_PER_LIST > requestIndex; requestIndex++)
   {
      DemoPrepare(&demoRequests[requestIndex], (int)(requestIndex % 2), 0);
      requestPointers[requestIndex] = &demoRequests[requestIndex];
   }
   startTime = DemoSeconds();
   /* All 20 are queued at once and transferred in parallel; the call
      returns when all 20 are delivered. */
   listResult = MDS_CURL_AdapterCollectList(&demoAdapterOperations, requestPointers, DEMO_URIS_PER_LIST, requestResults);
   for (requestIndex = 0; DEMO_URIS_PER_LIST > requestIndex; requestIndex++)
   {
      if ((MDS_CURL_SUCCESS == requestResults[requestIndex]) && (200 == demoRequests[requestIndex].httpStatusCode))
      {
         successCount++;
      }
      else
      {
         printf("   thread %2ld  URI %d failed: %s\n", threadIndex, requestIndex, MDS_CURL_ResultName(requestResults[requestIndex]));
      }
      free(demoRequests[requestIndex].responseBody);
   }
   printf("   thread %2ld  list of %d URIs : %d OK, %s, %.2f s\n", threadIndex, DEMO_URIS_PER_LIST, successCount,
      MDS_CURL_ResultName(listResult), DemoSeconds() - startTime);
   return NULL;
}

int main(int argumentCount, char **argumentValues)
{
   MDS_CURL_Configuration configuration;
   DemoPropertyRequest demoRequest;
   DemoPropertyRequest listRequests[4];
   void *listPointers[4];
   int listResults[4];
   pthread_t demoThreads[DEMO_THREAD_COUNT];
   long threadIndex;
   int listIndex;
   int collectionResult;
   double startTime;

   if (2 > argumentCount)
   {
      printf("usage: %s <base-url>\n", argumentValues[0]);
      return 1;
   }
   demoBaseUrl = argumentValues[1];

   /* Once at start-up. */
   MDS_CURL_ConfigurationGetDefaults(&configuration);
   configuration.maximumActiveTransfers = 32u;           /* parallel transfers */
   configuration.maximumHostConnections = 32u;           /* parallel connections to one server */
   configuration.highPriorityReservedTransfers = 4u;     /* slots kept free for UI requests */
   configuration.networkThreadNiceIncrement = 5;         /* UI threads win the CPU */
   configuration.compressionEnabled = 1;                 /* gzip XML on slow links */
   configuration.perRequestReportEnabled = 0;
   collectionResult = MDS_CURL_InitializeWithConfiguration(&configuration);
   if (MDS_CURL_SUCCESS != collectionResult)
   {
      printf("init failed: %s\n", MDS_CURL_ResultName(collectionResult));
      return 1;
   }

   /* =============================================================== B */
   printf("B. One URI: MDS_CURL_AdapterCollect\n");
   DemoPrepare(&demoRequest, 0, 0);
   collectionResult = MDS_CURL_AdapterCollect(&demoAdapterOperations, &demoRequest);
   printf("   %s http=%ld bytes=%zu\n", MDS_CURL_ResultName(collectionResult), demoRequest.httpStatusCode, demoRequest.responseBodySize);
   free(demoRequest.responseBody);

   /* =============================================================== C */
   printf("C. Many URIs, one call: MDS_CURL_AdapterCollectList\n");
   for (listIndex = 0; 4 > listIndex; listIndex++)
   {
      DemoPrepare(&listRequests[listIndex], (int)(listIndex % 2), 0);
      listPointers[listIndex] = &listRequests[listIndex];
   }
   collectionResult = MDS_CURL_AdapterCollectList(&demoAdapterOperations, listPointers, 4u, listResults);
   printf("   list: %s\n", MDS_CURL_ResultName(collectionResult));
   for (listIndex = 0; 4 > listIndex; listIndex++)
   {
      printf("   [%d] %s %s http=%ld bytes=%zu\n", listIndex, (0 != listRequests[listIndex].isPng) ? "PNG" : "XML",
         MDS_CURL_ResultName(listResults[listIndex]), listRequests[listIndex].httpStatusCode, listRequests[listIndex].responseBodySize);
      free(listRequests[listIndex].responseBody);
   }
   /* The same function with count 1 = single URI:
      void *onlyOne[1] = { &demoRequest };
      MDS_CURL_AdapterCollectList(&demoAdapterOperations, onlyOne, 1u, NULL); */

   /* =========================================================== D + E */
   printf("D. 16 threads at once (8 single-URI threads, 8 list threads of %d URIs)\n", DEMO_URIS_PER_LIST);
   startTime = DemoSeconds();
   for (threadIndex = 0; DEMO_THREAD_COUNT > threadIndex; threadIndex++)
   {
      pthread_create(&demoThreads[threadIndex], NULL,
         (0 == (threadIndex % 2)) ? DemoSingleUriThread : DemoUriListThread, (void *)threadIndex);
   }

   printf("E. UI request with HIGH priority while the 16 threads are busy\n");
   DemoPrepare(&demoRequest, 1, 1);
   {
      double uiStart = DemoSeconds();
      collectionResult = MDS_CURL_AdapterCollect(&demoAdapterOperations, &demoRequest);
      printf("   UI request: %s http=%ld in %.3f s\n", MDS_CURL_ResultName(collectionResult), demoRequest.httpStatusCode, DemoSeconds() - uiStart);
   }
   free(demoRequest.responseBody);

   for (threadIndex = 0; DEMO_THREAD_COUNT > threadIndex; threadIndex++)
   {
      pthread_join(demoThreads[threadIndex], NULL);
   }
   printf("   all 16 threads finished in %.2f s (%d URIs)\n", DemoSeconds() - startTime,
      (DEMO_THREAD_COUNT / 2) * (DEMO_SINGLE_CALLS_PER_THREAD + DEMO_URIS_PER_LIST));

   /* Once at exit. */
   MDS_CURL_Shutdown();
   return 0;
}
