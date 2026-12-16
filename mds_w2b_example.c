/******************************************************************************
 * File Name    : mds_w2b_example.c
 * Module       : MDS White-To-Black Usage Example
 * Description  : Minimal example of calling the MDS white-to-black API from
 *                application code that already has the image in memory.
 *
 * Responsibilities:
 *    1. Detect the image type of a received buffer.
 *    2. Convert a white PNG logo to black (validation in the same pass).
 *    3. Handle every result status and release the output buffer.
 *
 * Dependencies:
 *    mds_white2black.h, mds_types.h, libpng, zlib.
 *
 * Notes:
 *    Build : gcc -O3 -std=c99 -o mds_w2b_example mds_w2b_example.c
 *            mds_white2black.c -lpng
 *    Run   : ./mds_w2b_example logo_white.png logo_black.png
 *    File reading in main() only simulates the buffer that the MDS
 *    application receives (network, shared memory ...).
 ******************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mds_white2black.h"

/* Pixels with R, G and B >= this value are treated as white. */
#define MDS_W2B_EXAMPLE_THRESHOLD   200U

/******************************************************************************
 * Function Name : MDS_W2B_EXAMPLE_ConvertLogo
 *
 * Description:
 *    Converts a white logo held in memory to black and returns the new PNG.
 *    This is the function to copy into the MDS application.
 *
 * Parameters:
 *    pui8LogoData
 *       Input - Received image bytes (not modified).
 *    ui32LogoLength
 *       Input - Number of received bytes.
 *    ppui8BlackLogo
 *       Output - Receives the converted PNG, NULL on failure.
 *    pui32BlackLogoLength
 *       Output - Receives its length, 0 on failure.
 *
 * Return:
 *     0 - Converted successfully.
 *    -1 - Not a PNG, damaged, too large or out of memory (reason printed).
 *
 * Execution:
 *    1. Detect the image type (cheap, magic bytes only) for logging.
 *    2. Convert; the same pass validates CRCs, zlib data and IEND.
 *    3. Accept OK and OK_WITH_WARNINGS; report every other status.
 *
 * Memory Management:
 *    On success the caller owns *ppui8BlackLogo and must release it with
 *    MDS_W2B_ReleaseOutput().
 *
 * Notes:
 *    TRUNCATED usually means an incomplete transfer (retry the download);
 *    CORRUPT means damaged data (download the whole image again).
 ******************************************************************************/
static INT32 MDS_W2B_EXAMPLE_ConvertLogo(
   const UINT8 *pui8LogoData,
   UINT32 ui32LogoLength,
   UINT8 **ppui8BlackLogo,
   UINT32 *pui32BlackLogoLength
)
{
   MDS_W2B_Info stInfo;
   eMDS_W2B_Format enFormat = eMDS_W2B_FORMAT_UNKNOWN;
   eMDS_W2B_Status enStatus = eMDS_W2B_STATUS_OK;
   INT32 i32Result = -1;

   memset(&stInfo, 0, sizeof(stInfo));

   if (ISNULL(pui8LogoData) || ISNULL(ppui8BlackLogo) || ISNULL(pui32BlackLogoLength))
   {
      return -1;
   }

   /* Format detection only reads the first bytes; useful for logging. */
   enFormat = MDS_W2B_DetectFormat(pui8LogoData, ui32LogoLength);
   printf("Input type : %s\n", MDS_W2B_GetFormatName(enFormat));

   /* One call: decode + validate + white-to-black + encode. */
   enStatus = MDS_W2B_ConvertWhiteToBlack(pui8LogoData, ui32LogoLength,
                                          MDS_W2B_EXAMPLE_THRESHOLD,
                                          ppui8BlackLogo, pui32BlackLogoLength,
                                          &stInfo);

   switch (enStatus)
   {
      case eMDS_W2B_STATUS_OK:
      case eMDS_W2B_STATUS_OK_WITH_WARNINGS:
      {
         printf("Converted  : %lux%lu, %lu -> %lu bytes\n",
                (unsigned long)stInfo.ui32Width, (unsigned long)stInfo.ui32Height,
                (unsigned long)ui32LogoLength, (unsigned long)*pui32BlackLogoLength);
         if (stInfo.ui32WarningCount > 0U)
         {
            printf("Warning    : %s\n", stInfo.acMessage);
         }
         i32Result = 0;
         break;
      }
      case eMDS_W2B_STATUS_ERR_TRUNCATED:
      {
         /* Data ended before IEND: the transfer was incomplete. */
         printf("Failed     : truncated - retry the download (%s)\n", stInfo.acMessage);
         break;
      }
      case eMDS_W2B_STATUS_ERR_CORRUPT:
      {
         /* CRC / zlib / header damage: the bytes themselves are wrong. */
         printf("Failed     : corrupt - download again (%s)\n", stInfo.acMessage);
         break;
      }
      default:
      {
         /* NOT_PNG, TOO_LARGE, NO_MEMORY, ENCODE, ARG. */
         printf("Failed     : %s (%s)\n", MDS_W2B_GetStatusText(enStatus), stInfo.acMessage);
         break;
      }
   }

   return i32Result;
}

/******************************************************************************
 * Function Name : main
 *
 * Description:
 *    Loads the input file into memory (simulating a received buffer),
 *    converts it and saves the result.
 *
 * Parameters:
 *    argc
 *       Input - Number of arguments (expects 3).
 *    argv
 *       Input - argv[1] input PNG, argv[2] output PNG.
 *
 * Return:
 *    0 on success, 1 on any failure.
 *
 * Execution:
 *    1. Read the input file into a buffer.
 *    2. Call MDS_W2B_EXAMPLE_ConvertLogo().
 *    3. Write the converted PNG.
 *    4. Release both buffers.
 *
 * Memory Management:
 *    pui8Input is freed with free(); pui8Output with MDS_W2B_ReleaseOutput().
 *
 * Notes:
 *    argc / argv keep their standard C names.
 ******************************************************************************/
int main(
   int argc,
   char **argv
)
{
   FILE *pstFile = NULL;
   UINT8 *pui8Input = NULL;
   UINT8 *pui8Output = NULL;
   UINT32 ui32InputLength = 0U;
   UINT32 ui32OutputLength = 0U;
   long lFileSize = 0L;
   INT32 i32ExitCode = 1;

   if (argc != 3)
   {
      printf("usage: %s <white_logo.png> <black_logo.png>\n", argv[0]);
      return 1;
   }

   /* Simulate the received buffer: read the whole file into memory. */
   pstFile = fopen(argv[1], "rb");
   if (ISNULL(pstFile))
   {
      printf("cannot open %s\n", argv[1]);
      return 1;
   }

   if ((fseek(pstFile, 0L, SEEK_END) == 0) && ((lFileSize = ftell(pstFile)) > 0L) &&
       (fseek(pstFile, 0L, SEEK_SET) == 0))
   {
      pui8Input = (UINT8 *)malloc((size_t)lFileSize);
      if (ISNOTNULL(pui8Input) && (fread(pui8Input, 1U, (size_t)lFileSize, pstFile) == (size_t)lFileSize))
      {
         ui32InputLength = (UINT32)lFileSize;
      }
   }
   (void)fclose(pstFile);
   pstFile = NULL;

   if (ui32InputLength == 0U)
   {
      printf("cannot read %s\n", argv[1]);
      free(pui8Input);
      pui8Input = NULL;
      return 1;
   }

   if (MDS_W2B_EXAMPLE_ConvertLogo(pui8Input, ui32InputLength, &pui8Output, &ui32OutputLength) == 0)
   {
      pstFile = fopen(argv[2], "wb");
      if (ISNOTNULL(pstFile))
      {
         if (fwrite(pui8Output, 1U, ui32OutputLength, pstFile) == (size_t)ui32OutputLength)
         {
            i32ExitCode = 0;
         }
         if (fclose(pstFile) != 0)
         {
            i32ExitCode = 1;
         }
         pstFile = NULL;
      }
   }

   /* Output belongs to the MDS module allocator; input to malloc(). */
   MDS_W2B_ReleaseOutput(pui8Output);
   pui8Output = NULL;
   free(pui8Input);
   pui8Input = NULL;

   return (int)i32ExitCode;
}
