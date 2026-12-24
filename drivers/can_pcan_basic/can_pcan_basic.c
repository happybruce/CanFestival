/*
 * CanFestival CAN driver using the PEAK-System PCAN-Basic API.
 *
 * busname formats:
 *   "0", "1", ...        -> PCAN_USBBUS1, PCAN_USBBUS2, ... (legacy compatible)
 *   "PCAN_USBBUS1"       -> PCAN_USBBUS1
 *   "USB1", "PCI1", "LAN1", etc.
 *
 * baudrate formats:
 *   "1M", "500K", "250K", "125K", "100K", "50K", "20K", "10K", "5K"
 *   or the numeric bit rate, e.g. "500000".
 */

#include <stdint.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) && !defined(__CYGWIN__)
/* PCANBasic.h relies on DWORD/WORD/BYTE from windows.h on Windows. */
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <PCANBasic.h>

#include "can_driver.h"

typedef struct
{
    TPCANHandle channel;
    TPCANBaudrate baudrate;
} s_PcanBasicContext;

static void pcan_sleep_ms(unsigned int milliseconds)
{
    if (milliseconds == 0)
        milliseconds = 1;
#if defined(_WIN32) && !defined(__CYGWIN__)
    Sleep(milliseconds);
#else
    usleep(milliseconds * 1000);
#endif
}

static int ci_equals(const char *value, const char *expected)
{
    while (*value && *expected)
    {
        if (tolower((unsigned char)*value) != tolower((unsigned char)*expected))
            return 0;
        ++value;
        ++expected;
    }
    return *value == '\0' && *expected == '\0';
}

static size_t ci_prefix_length(const char *value, const char *prefix)
{
    size_t length = 0;
    while (prefix[length] && value[length])
    {
        if (tolower((unsigned char)value[length]) != tolower((unsigned char)prefix[length]))
            break;
        ++length;
    }
    return prefix[length] == '\0' ? length : 0;
}

static void pcan_log_status(const char *operation, TPCANStatus status)
{
    char text[256] = {0};

    if (status == PCAN_ERROR_OK)
        return;

    CAN_GetErrorText(status, 0, text);
    fprintf(stderr, "PCAN-Basic %s failed (0x%04lx): %s\n",
            operation, (unsigned long)status, text[0] ? text : "unknown error");
}

static int parse_channel(const char *busname, TPCANHandle *channel)
{
    static const TPCANHandle usb[] = {
        PCAN_USBBUS1,  PCAN_USBBUS2,  PCAN_USBBUS3,  PCAN_USBBUS4,
        PCAN_USBBUS5,  PCAN_USBBUS6,  PCAN_USBBUS7,  PCAN_USBBUS8,
        PCAN_USBBUS9,  PCAN_USBBUS10, PCAN_USBBUS11, PCAN_USBBUS12,
        PCAN_USBBUS13, PCAN_USBBUS14, PCAN_USBBUS15, PCAN_USBBUS16
    };
    static const TPCANHandle pci[] = {
        PCAN_PCIBUS1,  PCAN_PCIBUS2,  PCAN_PCIBUS3,  PCAN_PCIBUS4,
        PCAN_PCIBUS5,  PCAN_PCIBUS6,  PCAN_PCIBUS7,  PCAN_PCIBUS8,
        PCAN_PCIBUS9,  PCAN_PCIBUS10, PCAN_PCIBUS11, PCAN_PCIBUS12,
        PCAN_PCIBUS13, PCAN_PCIBUS14, PCAN_PCIBUS15, PCAN_PCIBUS16
    };
    static const TPCANHandle lan[] = {
        PCAN_LANBUS1,  PCAN_LANBUS2,  PCAN_LANBUS3,  PCAN_LANBUS4,
        PCAN_LANBUS5,  PCAN_LANBUS6,  PCAN_LANBUS7,  PCAN_LANBUS8,
        PCAN_LANBUS9,  PCAN_LANBUS10, PCAN_LANBUS11, PCAN_LANBUS12,
        PCAN_LANBUS13, PCAN_LANBUS14, PCAN_LANBUS15, PCAN_LANBUS16
    };

    const TPCANHandle *channels = NULL;
    const size_t channel_count = sizeof (usb) / sizeof (usb[0]);
    const char *cursor = busname;
    const char *end = NULL;
    char *number_end = NULL;
    size_t prefix_length = 0;
    unsigned long number = 0;

    if (!cursor || !*cursor || !channel)
        return 0;

    while (isspace((unsigned char)*cursor))
        ++cursor;

    if (isdigit((unsigned char)*cursor))
    {
        number = strtoul(cursor, &number_end, 10);
        while (isspace((unsigned char)*number_end))
            ++number_end;
        if (*number_end != '\0' || number >= channel_count)
            return 0;
        *channel = usb[number];
        return 1;
    }

    cursor += ci_prefix_length(cursor, "PCAN_");

    prefix_length = ci_prefix_length(cursor, "USBBUS");
    if (prefix_length == 0)
        prefix_length = ci_prefix_length(cursor, "USB");
    if (prefix_length > 0)
        channels = usb;

    if (channels == NULL)
    {
        prefix_length = ci_prefix_length(cursor, "PCIBUS");
        if (prefix_length == 0)
            prefix_length = ci_prefix_length(cursor, "PCI");
        if (prefix_length > 0)
            channels = pci;
    }

    if (channels == NULL)
    {
        prefix_length = ci_prefix_length(cursor, "LANBUS");
        if (prefix_length == 0)
            prefix_length = ci_prefix_length(cursor, "LAN");
        if (prefix_length > 0)
            channels = lan;
    }

    if (channels == NULL)
        return 0;

    cursor += prefix_length;
    if (*cursor == '_' || *cursor == '-' || *cursor == ' ')
        ++cursor;

    if (!isdigit((unsigned char)*cursor))
        return 0;

    number = strtoul(cursor, &number_end, 10);
    end = number_end;
    while (isspace((unsigned char)*end))
        ++end;
    if (*end != '\0' || number < 1 || number > channel_count)
        return 0;

    *channel = channels[number - 1];
    return 1;
}

static int baudrate_from_bps(unsigned long bits_per_second, TPCANBaudrate *result)
{
    switch (bits_per_second)
    {
    case 1000000: *result = PCAN_BAUD_1M; return 1;
    case 500000:  *result = PCAN_BAUD_500K; return 1;
    case 250000:  *result = PCAN_BAUD_250K; return 1;
    case 125000:  *result = PCAN_BAUD_125K; return 1;
    case 100000:  *result = PCAN_BAUD_100K; return 1;
    case 50000:   *result = PCAN_BAUD_50K; return 1;
    case 20000:   *result = PCAN_BAUD_20K; return 1;
    case 10000:   *result = PCAN_BAUD_10K; return 1;
    case 5000:    *result = PCAN_BAUD_5K; return 1;
    default: return 0;
    }
}

static int translate_baudrate(const char *baudrate, TPCANBaudrate *result)
{
    if (!result)
        return 0;

    if (!baudrate || !*baudrate)
    {
        *result = PCAN_BAUD_500K;
        return 1;
    }

    if (ci_equals(baudrate, "1M"))
        *result = PCAN_BAUD_1M;
    else if (ci_equals(baudrate, "500K"))
        *result = PCAN_BAUD_500K;
    else if (ci_equals(baudrate, "250K"))
        *result = PCAN_BAUD_250K;
    else if (ci_equals(baudrate, "125K"))
        *result = PCAN_BAUD_125K;
    else if (ci_equals(baudrate, "100K"))
        *result = PCAN_BAUD_100K;
    else if (ci_equals(baudrate, "50K"))
        *result = PCAN_BAUD_50K;
    else if (ci_equals(baudrate, "20K"))
        *result = PCAN_BAUD_20K;
    else if (ci_equals(baudrate, "10K"))
        *result = PCAN_BAUD_10K;
    else if (ci_equals(baudrate, "5K"))
        *result = PCAN_BAUD_5K;
    else
    {
        char *end = NULL;
        unsigned long bits_per_second = 0;

        if (!isdigit((unsigned char)*baudrate))
            return 0;

        bits_per_second = strtoul(baudrate, &end, 10);
        while (isspace((unsigned char)*end))
            ++end;
        if (*end != '\0')
            return 0;

        return baudrate_from_bps(bits_per_second, result);
    }

    return 1;
}

uint8_t LIBAPI canReceive_driver(CAN_HANDLE fd0, Message *m)
{
    s_PcanBasicContext *context = (s_PcanBasicContext *)fd0;
    TPCANMsg message;

    if (!context || !m)
        return 1;

    for (;;)
    {
        TPCANStatus status;

        memset(&message, 0, sizeof (message));
        status = CAN_Read(context->channel, &message, NULL);

        if (status == PCAN_ERROR_QRCVEMPTY)
        {
            pcan_sleep_ms(1);
            continue;
        }

        if (status & PCAN_ERROR_ANYBUSERR)
        {
            pcan_log_status("CAN_Read", status);
            return 1;
        }

        if (status != PCAN_ERROR_OK)
        {
            pcan_log_status("CAN_Read", status);
            return 1;
        }

        if (message.MSGTYPE & PCAN_MESSAGE_STATUS)
            continue;

        m->cob_id = (uint16_t)(message.ID & 0x1FFFu);
        m->rtr = (message.MSGTYPE & PCAN_MESSAGE_RTR) ? 1 : 0;
        m->len = message.LEN > 8 ? 8 : message.LEN;
        memcpy(m->data, message.DATA, m->len);

#if defined DEBUG_MSG_CONSOLE_ON
        MSG("in : ");
        print_message(m);
#endif
        return 0;
    }
}

uint8_t LIBAPI canSend_driver(CAN_HANDLE fd0, Message const *m)
{
    s_PcanBasicContext *context = (s_PcanBasicContext *)fd0;
    TPCANMsg message;
    unsigned int attempt;

    if (!context || !m || m->len > 8)
        return 1;

    memset(&message, 0, sizeof (message));
    message.ID = m->cob_id;
    message.MSGTYPE = m->cob_id > 0x7FF ? PCAN_MESSAGE_EXTENDED : PCAN_MESSAGE_STANDARD;
    if (m->rtr)
        message.MSGTYPE |= PCAN_MESSAGE_RTR;
    message.LEN = m->len;
    memcpy(message.DATA, m->data, m->len);

    for (attempt = 0; attempt < 1000; ++attempt)
    {
        TPCANStatus status = CAN_Write(context->channel, &message);

        if (status == PCAN_ERROR_OK)
        {
#if defined DEBUG_MSG_CONSOLE_ON
            MSG("out : ");
            print_message(m);
#endif
            return 0;
        }

        if (status & PCAN_ERROR_ANYBUSERR)
        {
            pcan_log_status("CAN_Write", status);
            return 1;
        }

        if (status == PCAN_ERROR_XMTFULL || status == PCAN_ERROR_QXMTFULL)
        {
            pcan_sleep_ms(1);
            continue;
        }

        pcan_log_status("CAN_Write", status);
        return 1;
    }

    fprintf(stderr, "PCAN-Basic CAN_Write timed out\n");
    return 1;
}

uint8_t LIBAPI canChangeBaudRate_driver(CAN_HANDLE fd, char *baud)
{
    s_PcanBasicContext *context = (s_PcanBasicContext *)fd;
    TPCANBaudrate baudrate;
    TPCANStatus status;

    if (!context || !translate_baudrate(baud, &baudrate))
        return 1;

    status = CAN_Uninitialize(context->channel);
    if (status != PCAN_ERROR_OK)
    {
        pcan_log_status("CAN_Uninitialize", status);
        return 1;
    }

    status = CAN_Initialize(context->channel, baudrate, 0, 0, 0);
    if (status != PCAN_ERROR_OK)
    {
        pcan_log_status("CAN_Initialize", status);
        CAN_Initialize(context->channel, context->baudrate, 0, 0, 0);
        return 1;
    }

    context->baudrate = baudrate;
    return 0;
}

LIBPUBLIC CAN_HANDLE LIBAPI canOpen_driver(s_BOARD *board)
{
    s_PcanBasicContext *context = NULL;
    TPCANBaudrate baudrate;
    TPCANStatus status;
    TPCANHandle channel;

    if (!board || !parse_channel(board->busname, &channel))
    {
        fprintf(stderr, "Invalid PCAN-Basic channel '%s'\n", board ? board->busname : "(null)");
        return NULL;
    }

    if (!translate_baudrate(board->baudrate, &baudrate))
    {
        fprintf(stderr, "Invalid PCAN-Basic baudrate '%s'\n", board->baudrate);
        return NULL;
    }

    context = (s_PcanBasicContext *)malloc(sizeof (*context));
    if (!context)
        return NULL;

    context->channel = channel;
    context->baudrate = baudrate;

    status = CAN_Initialize(channel, baudrate, 0, 0, 0);
    if (status != PCAN_ERROR_OK)
    {
        pcan_log_status("CAN_Initialize", status);
        free(context);
        return NULL;
    }

    return context;
}

int LIBAPI canClose_driver(CAN_HANDLE fd0)
{
    s_PcanBasicContext *context = (s_PcanBasicContext *)fd0;
    TPCANStatus status;

    if (!context)
        return 0;

    status = CAN_Uninitialize(context->channel);
    if (status != PCAN_ERROR_OK)
        pcan_log_status("CAN_Uninitialize", status);

    free(context);
    return status == PCAN_ERROR_OK ? 0 : 1;
}
