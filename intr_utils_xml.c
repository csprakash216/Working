/****************************************************************************
 * File Name : intr_utils_xml.c
 * Description:
 *    Allocation-free XML entity conversion for embedded C applications.
 *    UTF-8 and XML 1.0 character constraints are validated on every call.
 * Copyright:
 *    Project source file. Add the applicable project copyright notice.
 ****************************************************************************/
#include "intr_utils_xml.h"
#include <limits.h>

#define INTR_UTILS_XML_NUL_SIZE       ((UINT32)1U)
#define INTR_UTILS_XML_MAX_CODE_POINT ((UINT32)0x10FFFFU)

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLIsValidCodePoint
 * Description:
 *    Checks whether a Unicode scalar value is permitted by XML 1.0 Char.
 * Parameters:
 *    ui32CodePoint - Unicode value to validate.
 * Return:
 *    1 when valid; otherwise 0.
 * Execution:
 *    Applies the XML 1.0 allowed ranges and excludes surrogate values.
 * Memory Management:
 *    No allocation or shared state.
 ****************************************************************************/
static INT32 eINTR_UTILS_XMLIsValidCodePoint(UINT32 ui32CodePoint)
{
   if ((ui32CodePoint == 0x09U) || (ui32CodePoint == 0x0AU) ||
       (ui32CodePoint == 0x0DU))
   {
      return 1;
   }

   if ((ui32CodePoint >= 0x20U) && (ui32CodePoint <= 0xD7FFU))
   {
      return 1;
   }

   if ((ui32CodePoint >= 0xE000U) && (ui32CodePoint <= 0xFFFDU))
   {
      return 1;
   }

   if ((ui32CodePoint >= 0x10000U) &&
       (ui32CodePoint <= INTR_UTILS_XML_MAX_CODE_POINT))
   {
      return 1;
   }

   return 0;
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLDecodeUTF8
 * Description:
 *    Decodes one UTF-8 sequence and rejects overlong, surrogate and invalid
 *    scalar encodings. The caller supplies the known remaining byte count.
 * Parameters:
 *    pccInputData - Current input byte position.
 *    ui32Remaining - Number of readable bytes before the string terminator.
 *    pui32Consumed - Receives sequence length in bytes.
 *    pui32CodePoint - Receives decoded Unicode scalar value.
 * Return:
 *    SUCCESS or INVALID_CHARACTER.
 * Execution:
 *    Determines sequence width, checks continuation bytes and applies the
 *    shortest-form and Unicode upper-bound restrictions.
 * Memory Management:
 *    No allocation; reads no more than ui32Remaining bytes.
 ****************************************************************************/
static INT32 eINTR_UTILS_XMLDecodeUTF8(PCCHAR pccInputData,
   UINT32 ui32Remaining, UINT32 *pui32Consumed, UINT32 *pui32CodePoint)
{
   UINT8 ui8First;
   UINT32 ui32CodePoint;
   UINT32 ui32Length;
   UINT32 ui32Index;
   UINT8 ui8Current;

   if ((ISNULL(pccInputData)) || (ISNULL(pui32Consumed)) ||
       (ISNULL(pui32CodePoint)) || (ui32Remaining == 0U))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }

   ui8First = (UINT8)pccInputData[0];
   ui32CodePoint = 0U;
   ui32Length = 0U;

   if (ui8First <= 0x7FU)
   {
      ui32CodePoint = (UINT32)ui8First;
      ui32Length = 1U;
   }
   else if ((ui8First >= 0xC2U) && (ui8First <= 0xDFU))
   {
      ui32CodePoint = (UINT32)(ui8First & 0x1FU);
      ui32Length = 2U;
   }
   else if ((ui8First >= 0xE0U) && (ui8First <= 0xEFU))
   {
      ui32CodePoint = (UINT32)(ui8First & 0x0FU);
      ui32Length = 3U;
   }
   else if ((ui8First >= 0xF0U) && (ui8First <= 0xF4U))
   {
      ui32CodePoint = (UINT32)(ui8First & 0x07U);
      ui32Length = 4U;
   }
   else
   {
      return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
   }

   if (ui32Length > ui32Remaining)
   {
      return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
   }

   for (ui32Index = 1U; ui32Index < ui32Length; ui32Index++)
   {
      ui8Current = (UINT8)pccInputData[ui32Index];
      if ((ui8Current & 0xC0U) != 0x80U)
      {
         return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
      }
      ui32CodePoint = (ui32CodePoint << 6U) | (UINT32)(ui8Current & 0x3FU);
   }

   if (((ui32Length == 2U) && (ui32CodePoint < 0x80U)) ||
       ((ui32Length == 3U) && (ui32CodePoint < 0x800U)) ||
       ((ui32Length == 4U) && (ui32CodePoint < 0x10000U)) ||
       (ui32CodePoint > INTR_UTILS_XML_MAX_CODE_POINT) ||
       ((ui32CodePoint >= 0xD800U) && (ui32CodePoint <= 0xDFFFU)) ||
       (eINTR_UTILS_XMLIsValidCodePoint(ui32CodePoint) == 0))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
   }

   *pui32Consumed = ui32Length;
   *pui32CodePoint = ui32CodePoint;
   return eINTR_UTILS_XML_STATUS_SUCCESS;
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLParseReference
 * Description:
 *    Parses one predefined or numeric XML character reference.
 * Parameters:
 *    pccInputData - Pointer to ampersand at the start of the reference.
 *    ui32Remaining - Readable bytes remaining in the input string.
 *    pui32Consumed - Receives the full reference length including semicolon.
 *    pui32CodePoint - Receives the referenced Unicode value.
 * Return:
 *    SUCCESS or INVALID_ENTITY / INVALID_CHARACTER.
 * Execution:
 *    Matches the five predefined names or parses decimal/hexadecimal digits
 *    with overflow checks, then validates the resulting XML character.
 * Memory Management:
 *    No allocation; bounded reads only.
 ****************************************************************************/
static INT32 eINTR_UTILS_XMLParseReference(PCCHAR pccInputData,
   UINT32 ui32Remaining, UINT32 *pui32Consumed, UINT32 *pui32CodePoint)
{
   UINT32 ui32Index;
   UINT32 ui32Base;
   UINT32 ui32Digit;
   UINT32 ui32Value;
   UINT32 ui32Digits;
   UINT8 ui8Character;

   if ((ISNULL(pccInputData)) || (ISNULL(pui32Consumed)) ||
       (ISNULL(pui32CodePoint)) || (ui32Remaining < 2U) ||
       (pccInputData[0] != '&'))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
   }

   if ((ui32Remaining >= 5U) && (pccInputData[1] == 'a') &&
       (pccInputData[2] == 'm') && (pccInputData[3] == 'p') &&
       (pccInputData[4] == ';'))
   {
      *pui32Consumed = 5U; *pui32CodePoint = 0x26U;
      return eINTR_UTILS_XML_STATUS_SUCCESS;
   }
   if ((ui32Remaining >= 4U) && (pccInputData[1] == 'l') &&
       (pccInputData[2] == 't') && (pccInputData[3] == ';'))
   {
      *pui32Consumed = 4U; *pui32CodePoint = 0x3CU;
      return eINTR_UTILS_XML_STATUS_SUCCESS;
   }
   if ((ui32Remaining >= 4U) && (pccInputData[1] == 'g') &&
       (pccInputData[2] == 't') && (pccInputData[3] == ';'))
   {
      *pui32Consumed = 4U; *pui32CodePoint = 0x3EU;
      return eINTR_UTILS_XML_STATUS_SUCCESS;
   }
   if ((ui32Remaining >= 6U) && (pccInputData[1] == 'q') &&
       (pccInputData[2] == 'u') && (pccInputData[3] == 'o') &&
       (pccInputData[4] == 't') && (pccInputData[5] == ';'))
   {
      *pui32Consumed = 6U; *pui32CodePoint = 0x22U;
      return eINTR_UTILS_XML_STATUS_SUCCESS;
   }
   if ((ui32Remaining >= 6U) && (pccInputData[1] == 'a') &&
       (pccInputData[2] == 'p') && (pccInputData[3] == 'o') &&
       (pccInputData[4] == 's') && (pccInputData[5] == ';'))
   {
      *pui32Consumed = 6U; *pui32CodePoint = 0x27U;
      return eINTR_UTILS_XML_STATUS_SUCCESS;
   }

   if (pccInputData[1] != '#')
   {
      return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
   }

   ui32Index = 2U;
   ui32Base = 10U;
   if ((ui32Index < ui32Remaining) &&
       ((pccInputData[ui32Index] == 'x') ||
        (pccInputData[ui32Index] == 'X')))
   {
      ui32Base = 16U;
      ui32Index++;
   }

   ui32Value = 0U;
   ui32Digits = 0U;
   while (ui32Index < ui32Remaining)
   {
      ui8Character = (UINT8)pccInputData[ui32Index];
      if (ui8Character == ';')
      {
         break;
      }

      if ((ui8Character >= '0') && (ui8Character <= '9'))
      {
         ui32Digit = (UINT32)(ui8Character - '0');
      }
      else if ((ui32Base == 16U) && (ui8Character >= 'a') &&
               (ui8Character <= 'f'))
      {
         ui32Digit = (UINT32)(ui8Character - 'a') + 10U;
      }
      else if ((ui32Base == 16U) && (ui8Character >= 'A') &&
               (ui8Character <= 'F'))
      {
         ui32Digit = (UINT32)(ui8Character - 'A') + 10U;
      }
      else
      {
         return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
      }

      if (ui32Digit >= ui32Base)
      {
         return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
      }
      if (ui32Value > ((UINT32_MAX - ui32Digit) / ui32Base))
      {
         return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
      }
      ui32Value = (ui32Value * ui32Base) + ui32Digit;
      ui32Digits++;
      ui32Index++;
   }

   if ((ui32Digits == 0U) || (ui32Index >= ui32Remaining) ||
       (pccInputData[ui32Index] != ';'))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_ENTITY;
   }

   if (eINTR_UTILS_XMLIsValidCodePoint(ui32Value) == 0)
   {
      return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
   }

   *pui32Consumed = ui32Index + 1U;
   *pui32CodePoint = ui32Value;
   return eINTR_UTILS_XML_STATUS_SUCCESS;
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLAppendUTF8
 * Description:
 *    Writes one validated Unicode scalar as UTF-8, or measures its width.
 * Parameters:
 *    ui32CodePoint - Valid XML Unicode scalar.
 *    pcOutputData - Output buffer, or NULL for measurement-only operation.
 *    ui32OutputBufferSize - Available output capacity.
 *    pui32OutputOffset - Current offset; updated after a successful append.
 * Return:
 *    SUCCESS, INVALID_CHARACTER or BUFFER_TOO_SMALL.
 * Execution:
 *    Determines UTF-8 width and checks capacity before writing any bytes.
 * Memory Management:
 *    No allocation.
 ****************************************************************************/
static INT32 eINTR_UTILS_XMLAppendUTF8(UINT32 ui32CodePoint,
   PCHAR pcOutputData, UINT32 ui32OutputBufferSize, UINT32 *pui32OutputOffset)
{
   UINT32 ui32Length;
   UINT32 ui32Offset;

   if ((ISNULL(pui32OutputOffset)) ||
       (eINTR_UTILS_XMLIsValidCodePoint(ui32CodePoint) == 0))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_CHARACTER;
   }

   ui32Offset = *pui32OutputOffset;
   if (ui32CodePoint <= 0x7FU)
   {
      ui32Length = 1U;
   }
   else if (ui32CodePoint <= 0x7FFU)
   {
      ui32Length = 2U;
   }
   else if (ui32CodePoint <= 0xFFFFU)
   {
      ui32Length = 3U;
   }
   else
   {
      ui32Length = 4U;
   }

   if (ui32Offset > (UINT32_MAX - ui32Length))
   {
      return eINTR_UTILS_XML_STATUS_SIZE_OVERFLOW;
   }
   if (ISNOTNULL(pcOutputData) &&
       ((ui32Offset > ui32OutputBufferSize) ||
        (ui32Length > (ui32OutputBufferSize - ui32Offset))))
   {
      return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
   }

   if (ISNOTNULL(pcOutputData))
   {
      if (ui32Length == 1U)
      {
         pcOutputData[ui32Offset] = (char)ui32CodePoint;
      }
      else if (ui32Length == 2U)
      {
         pcOutputData[ui32Offset] = (char)(0xC0U | (ui32CodePoint >> 6U));
         pcOutputData[ui32Offset + 1U] = (char)(0x80U | (ui32CodePoint & 0x3FU));
      }
      else if (ui32Length == 3U)
      {
         pcOutputData[ui32Offset] = (char)(0xE0U | (ui32CodePoint >> 12U));
         pcOutputData[ui32Offset + 1U] = (char)(0x80U | ((ui32CodePoint >> 6U) & 0x3FU));
         pcOutputData[ui32Offset + 2U] = (char)(0x80U | (ui32CodePoint & 0x3FU));
      }
      else
      {
         pcOutputData[ui32Offset] = (char)(0xF0U | (ui32CodePoint >> 18U));
         pcOutputData[ui32Offset + 1U] = (char)(0x80U | ((ui32CodePoint >> 12U) & 0x3FU));
         pcOutputData[ui32Offset + 2U] = (char)(0x80U | ((ui32CodePoint >> 6U) & 0x3FU));
         pcOutputData[ui32Offset + 3U] = (char)(0x80U | (ui32CodePoint & 0x3FU));
      }
   }

   *pui32OutputOffset = ui32Offset + ui32Length;
   return eINTR_UTILS_XML_STATUS_SUCCESS;
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLTransform
 * Description:
 *    Shared two-pass engine for XML encoding and decoding.
 * Parameters:
 *    pccInputData - Null-terminated input.
 *    pcOutputData - Output buffer, or NULL to calculate the payload size.
 *    ui32OutputBufferSize - Output capacity when writing.
 *    pui32RequiredSize - Receives total capacity including NUL.
 *    bDecode - Nonzero selects decoding; zero selects encoding.
 * Return:
 *    A status from eINTR_UTILS_XMLStatus.
 * Execution:
 *    Walks input once, validates UTF-8/XML characters, transforms entities,
 *    and either measures or writes. Public APIs call it first to measure.
 * Memory Management:
 *    No allocation or global mutable state.
 ****************************************************************************/
static INT32 eINTR_UTILS_XMLTransform(PCCHAR pccInputData, PCHAR pcOutputData,
   UINT32 ui32OutputBufferSize, UINT32 *pui32RequiredSize, EI_BOOLEAN bDecode)
{
   UINT32 ui32InputLength;
   UINT32 ui32InputOffset;
   UINT32 ui32OutputOffset;
   UINT32 ui32Consumed;
   UINT32 ui32CodePoint;
   UINT32 ui32CopyLength;
   UINT32 ui32Index;
   INT32 i32Status;
   PCCHAR pccEntity;

   if ((ISNULL(pccInputData)) || (ISNULL(pui32RequiredSize)))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }

   ui32InputLength = 0U;
   while (pccInputData[ui32InputLength] != '\0')
   {
      if (ui32InputLength == UINT32_MAX - 1U)
      {
         return eINTR_UTILS_XML_STATUS_SIZE_OVERFLOW;
      }
      ui32InputLength++;
   }

   ui32InputOffset = 0U;
   ui32OutputOffset = 0U;
   while (ui32InputOffset < ui32InputLength)
   {
      if (bDecode != 0U)
      {
         if (pccInputData[ui32InputOffset] == '&')
         {
            i32Status = eINTR_UTILS_XMLParseReference(
               &pccInputData[ui32InputOffset], ui32InputLength - ui32InputOffset,
               &ui32Consumed, &ui32CodePoint);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            i32Status = eINTR_UTILS_XMLAppendUTF8(ui32CodePoint, pcOutputData,
               ui32OutputBufferSize, &ui32OutputOffset);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            ui32InputOffset += ui32Consumed;
         }
         else
         {
            i32Status = eINTR_UTILS_XMLDecodeUTF8(
               &pccInputData[ui32InputOffset], ui32InputLength - ui32InputOffset,
               &ui32Consumed, &ui32CodePoint);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            i32Status = eINTR_UTILS_XMLAppendUTF8(ui32CodePoint, pcOutputData,
               ui32OutputBufferSize, &ui32OutputOffset);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            ui32InputOffset += ui32Consumed;
         }
      }
      else
      {
         if (pccInputData[ui32InputOffset] == '&')
         {
            /* Preserve a complete valid reference instead of double-encoding it. */
            i32Status = eINTR_UTILS_XMLParseReference(
               &pccInputData[ui32InputOffset], ui32InputLength - ui32InputOffset,
               &ui32Consumed, &ui32CodePoint);
            if (i32Status == eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               ui32CopyLength = ui32Consumed;
               if (pcOutputData != NULL)
               {
                  if ((ui32OutputOffset > ui32OutputBufferSize) ||
                      (ui32CopyLength > (ui32OutputBufferSize - ui32OutputOffset)))
                  {
                     return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
                  }
                  for (ui32Index = 0U; ui32Index < ui32CopyLength; ui32Index++)
                  {
                     pcOutputData[ui32OutputOffset + ui32Index] =
                        pccInputData[ui32InputOffset + ui32Index];
                  }
               }
               if (ui32OutputOffset > (UINT32_MAX - ui32CopyLength))
               {
                  return eINTR_UTILS_XML_STATUS_SIZE_OVERFLOW;
               }
               ui32OutputOffset += ui32CopyLength;
               ui32InputOffset += ui32Consumed;
               continue;
            }
            /* A literal ampersand is escaped; malformed references are not copied. */
            pccEntity = "&amp;";
            ui32CopyLength = 5U;
         }
         else if (pccInputData[ui32InputOffset] == '<')
         {
            pccEntity = "&lt;"; ui32CopyLength = 4U;
         }
         else if (pccInputData[ui32InputOffset] == '>')
         {
            pccEntity = "&gt;"; ui32CopyLength = 4U;
         }
         else if (pccInputData[ui32InputOffset] == '"')
         {
            pccEntity = "&quot;"; ui32CopyLength = 6U;
         }
         else if (pccInputData[ui32InputOffset] == '\'')
         {
            pccEntity = "&apos;"; ui32CopyLength = 6U;
         }
         else
         {
            i32Status = eINTR_UTILS_XMLDecodeUTF8(
               &pccInputData[ui32InputOffset], ui32InputLength - ui32InputOffset,
               &ui32Consumed, &ui32CodePoint);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            i32Status = eINTR_UTILS_XMLAppendUTF8(ui32CodePoint, pcOutputData,
               ui32OutputBufferSize, &ui32OutputOffset);
            if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
            {
               return i32Status;
            }
            ui32InputOffset += ui32Consumed;
            continue;
         }

         if (pcOutputData != NULL)
         {
            if ((ui32OutputOffset > ui32OutputBufferSize) ||
                (ui32CopyLength > (ui32OutputBufferSize - ui32OutputOffset)))
            {
               return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
            }
            for (ui32Index = 0U; ui32Index < ui32CopyLength; ui32Index++)
            {
               pcOutputData[ui32OutputOffset + ui32Index] = pccEntity[ui32Index];
            }
         }
         if (ui32OutputOffset > (UINT32_MAX - ui32CopyLength))
         {
            return eINTR_UTILS_XML_STATUS_SIZE_OVERFLOW;
         }
         ui32OutputOffset += ui32CopyLength;
         ui32InputOffset++;
      }
   }

   if (ui32OutputOffset == UINT32_MAX)
   {
      return eINTR_UTILS_XML_STATUS_SIZE_OVERFLOW;
   }
   *pui32RequiredSize = ui32OutputOffset + INTR_UTILS_XML_NUL_SIZE;

   if (pcOutputData != NULL)
   {
      if (ui32OutputBufferSize < *pui32RequiredSize)
      {
         return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
      }
      pcOutputData[ui32OutputOffset] = '\0';
   }

   return eINTR_UTILS_XML_STATUS_SUCCESS;
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLEncode
 * Description:
 *    Public two-pass XML encoder.
 * Parameters:
 *    pccInputData - Null-terminated UTF-8 input.
 *    pcOutputData - Caller-owned output buffer.
 *    ui32OutputBufferSize - Output capacity in bytes.
 *    pui32RequiredSize - Required capacity including NUL.
 * Return:
 *    Status from eINTR_UTILS_XMLTransform.
 * Execution:
 *    Measures first, rejects insufficient capacity, then performs the write.
 * Memory Management:
 *    No allocation; input and output must not overlap.
 ****************************************************************************/
INT32 eINTR_UTILS_XMLEncode(PCCHAR pccInputData, PCHAR pcOutputData,
   UINT32 ui32OutputBufferSize, UINT32 *pui32RequiredSize)
{
   UINT32 ui32RequiredSize;
   INT32 i32Status;

   if ((ISNULL(pccInputData)) || (ISNULL(pcOutputData)) ||
       (ISNULL(pui32RequiredSize)))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }
   *pui32RequiredSize = 0U;
   if (ui32OutputBufferSize > 0U)
   {
      pcOutputData[0] = '\0';
   }

   i32Status = eINTR_UTILS_XMLTransform(pccInputData, NULL, 0U,
      &ui32RequiredSize, 0U);
   if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
   {
      return i32Status;
   }
   *pui32RequiredSize = ui32RequiredSize;
   if (ui32OutputBufferSize < ui32RequiredSize)
   {
      return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
   }
   return eINTR_UTILS_XMLTransform(pccInputData, pcOutputData,
      ui32OutputBufferSize, pui32RequiredSize, 0U);
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLDecode
 * Description:
 *    Public strict XML entity decoder.
 * Parameters:
 *    pccInputData - Null-terminated XML input.
 *    pcOutputData - Caller-owned output buffer.
 *    ui32OutputBufferSize - Output capacity in bytes.
 *    pui32RequiredSize - Required capacity including NUL.
 * Return:
 *    Status from eINTR_UTILS_XMLTransform.
 * Execution:
 *    Measures and validates first, checks capacity, then writes output.
 * Memory Management:
 *    No allocation; input and output must not overlap.
 ****************************************************************************/
INT32 eINTR_UTILS_XMLDecode(PCCHAR pccInputData, PCHAR pcOutputData,
   UINT32 ui32OutputBufferSize, UINT32 *pui32RequiredSize)
{
   UINT32 ui32RequiredSize;
   INT32 i32Status;

   if ((ISNULL(pccInputData)) || (ISNULL(pcOutputData)) ||
       (ISNULL(pui32RequiredSize)))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }
   *pui32RequiredSize = 0U;
   if (ui32OutputBufferSize > 0U)
   {
      pcOutputData[0] = '\0';
   }

   i32Status = eINTR_UTILS_XMLTransform(pccInputData, NULL, 0U,
      &ui32RequiredSize, 1U);
   if (i32Status != eINTR_UTILS_XML_STATUS_SUCCESS)
   {
      return i32Status;
   }
   *pui32RequiredSize = ui32RequiredSize;
   if (ui32OutputBufferSize < ui32RequiredSize)
   {
      return eINTR_UTILS_XML_STATUS_BUFFER_TOO_SMALL;
   }
   return eINTR_UTILS_XMLTransform(pccInputData, pcOutputData,
      ui32OutputBufferSize, pui32RequiredSize, 1U);
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLGetEncodedSize
 * Description:
 *    Calculates the encoded buffer capacity including the NUL byte.
 * Parameters:
 *    pccInputData - Null-terminated UTF-8 input.
 *    pui32RequiredSize - Receives required capacity.
 * Return:
 *    Status from the encoding validation/measurement pass.
 * Execution:
 *    Invokes the shared transform engine without an output buffer.
 * Memory Management:
 *    No allocation.
 ****************************************************************************/
INT32 eINTR_UTILS_XMLGetEncodedSize(PCCHAR pccInputData,
   UINT32 *pui32RequiredSize)
{
   if (ISNULL(pui32RequiredSize))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }
   *pui32RequiredSize = 0U;
   return eINTR_UTILS_XMLTransform(pccInputData, NULL, 0U,
      pui32RequiredSize, 0U);
}

/****************************************************************************
 * Function Name : eINTR_UTILS_XMLGetDecodedSize
 * Description:
 *    Calculates decoded buffer capacity including the NUL byte.
 * Parameters:
 *    pccInputData - Null-terminated XML input.
 *    pui32RequiredSize - Receives required capacity.
 * Return:
 *    Status from the decoding validation/measurement pass.
 * Execution:
 *    Invokes the shared transform engine without an output buffer.
 * Memory Management:
 *    No allocation.
 ****************************************************************************/
INT32 eINTR_UTILS_XMLGetDecodedSize(PCCHAR pccInputData,
   UINT32 *pui32RequiredSize)
{
   if (ISNULL(pui32RequiredSize))
   {
      return eINTR_UTILS_XML_STATUS_INVALID_PARAMETER;
   }
   *pui32RequiredSize = 0U;
   return eINTR_UTILS_XMLTransform(pccInputData, NULL, 0U,
      pui32RequiredSize, 1U);
}
