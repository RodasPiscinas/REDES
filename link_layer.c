// RCOM 2026/2027
//
// Link layer protocol implementation

#include "link_layer.h"
#include "serial_port.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// MISC
#define _POSIX_SOURCE 1
#define FRAME_BUFFER_SIZE (2 * MAX_PAYLOAD_SIZE + 16)

#define FLAG 0x7E
#define ESC 0x7D
#define ESC_XOR 0x20

#define A_TX 0x03
#define A_RX 0x01

#define C_SET 0x03
#define C_UA 0x07
#define C_DISC 0x0B
#define C_RR0 0xAA
#define C_RR1 0xAB
#define C_REJ0 0x54
#define C_REJ1 0x55
#define C_I0 0x00
#define C_I1 0x80

#define FRAME_OK 0
#define FRAME_ERROR -1
#define FRAME_BCC2_ERROR -2
#define FRAME_TIMEOUT -3

typedef enum
{
    START,
    FLAG_RCV,
    A_RCV,
    C_RCV,
    BCC_OK,
    READ_DATA,
    STOP_STATE
} State;

typedef struct
{
    int iFramesSent;
    int iFramesReceived;
    int retransmissions;
    int timeouts;
    int bcc2Errors;
    int rejSent;
    int rejReceived;
    int duplicatesReceived;
} ProtocolStats;

static LinkLayer connectionParameters;
static int frameTxNum = 0; // N(s): sequence number of the next I frame sent by Tx
static int frameRxNum = 0; // N(r): sequence number expected by Rx
static ProtocolStats stats = {0};

static volatile sig_atomic_t alarmEnabled = FALSE;
static volatile sig_atomic_t alarmExpired = FALSE;

static void alarmHandler(int signal)
{
    (void)signal;
    alarmEnabled = FALSE;
    alarmExpired = TRUE;
}

static int setupAlarm(void)
{
    struct sigaction act = {0};
    act.sa_handler = alarmHandler;
    sigemptyset(&act.sa_mask);
    act.sa_flags = 0;

    if (sigaction(SIGALRM, &act, NULL) == -1)
    {
        perror("sigaction");
        return -1;
    }

    return 0;
}

static void startAlarm(void)
{
    alarmExpired = FALSE;
    alarmEnabled = TRUE;
    alarm(connectionParameters.timeout);
}

static void stopAlarm(void)
{
    alarm(0);
    alarmEnabled = FALSE;
    alarmExpired = FALSE;
}

static void registerTimeout(void)
{
    stats.timeouts++;
    printf("Timeout #%d\n", stats.timeouts);
}

static int writeCompleteFrame(const unsigned char *frame, int frameSize)
{
    int totalWritten = 0;

    while (totalWritten < frameSize)
    {
        int written = writeBytesSerialPort(frame + totalWritten, frameSize - totalWritten);
        if (written < 0)
        {
            perror("writeBytesSerialPort");
            return -1;
        }
        if (written == 0)
        {
            return -1;
        }
        totalWritten += written;
    }

    return totalWritten;
}

static int sendSupervisionFrame(unsigned char address, unsigned char control)
{
    unsigned char frame[5] = {
        FLAG,
        address,
        control,
        (unsigned char)(address ^ control),
        FLAG};

    return writeCompleteFrame(frame, 5) == 5 ? 0 : -1;
}

/*
 * Reads one complete frame using a byte-by-byte state machine.
 *
 * For supervision frames, payload/payloadSize may be NULL.
 * For I frames, payload receives the de-stuffed application packet and BCC2 is
 * checked before FRAME_OK is returned.
 */
static int readFrame(unsigned char *address,
                     unsigned char *control,
                     unsigned char *payload,
                     int *payloadSize)
{
    State state = START;
    unsigned char byte = 0;
    unsigned char frameData[FRAME_BUFFER_SIZE];
    int dataIndex = 0;
    int escaped = FALSE;

    if (payloadSize != NULL)
    {
        *payloadSize = 0;
    }

    while (state != STOP_STATE)
    {
        int res = readByteSerialPort(&byte);

        if (res < 0)
        {
            if (errno == EINTR)
            {
                if (alarmExpired || !alarmEnabled)
                {
                    return FRAME_TIMEOUT;
                }
                continue;
            }
            return FRAME_ERROR;
        }

        if (res == 0)
        {
            if (alarmExpired || !alarmEnabled)
            {
                return FRAME_TIMEOUT;
            }
            continue;
        }

        switch (state)
        {
        case START:
            if (byte == FLAG)
            {
                state = FLAG_RCV;
            }
            break;

        case FLAG_RCV:
            if (byte == FLAG)
            {
                // Multiple opening flags are valid; stay synchronized.
            }
            else if (byte == A_TX || byte == A_RX)
            {
                *address = byte;
                state = A_RCV;
            }
            else
            {
                state = START;
            }
            break;

        case A_RCV:
            if (byte == FLAG)
            {
                state = FLAG_RCV;
            }
            else
            {
                *control = byte;
                state = C_RCV;
            }
            break;

        case C_RCV:
            if (byte == FLAG)
            {
                state = FLAG_RCV;
            }
            else if (byte == (unsigned char)(*address ^ *control))
            {
                if (*control == C_I0 || *control == C_I1)
                {
                    dataIndex = 0;
                    escaped = FALSE;
                    state = READ_DATA;
                }
                else
                {
                    state = BCC_OK;
                }
            }
            else
            {
                // Invalid BCC1: ignore the frame, as required by the protocol.
                state = START;
            }
            break;

        case BCC_OK:
            if (byte == FLAG)
            {
                state = STOP_STATE;
            }
            else
            {
                state = START;
            }
            break;

        case READ_DATA:
            if (escaped)
            {
                if (byte == (unsigned char)(FLAG ^ ESC_XOR))
                {
                    if (dataIndex >= FRAME_BUFFER_SIZE)
                        return FRAME_ERROR;
                    frameData[dataIndex++] = FLAG;
                }
                else if (byte == (unsigned char)(ESC ^ ESC_XOR))
                {
                    if (dataIndex >= FRAME_BUFFER_SIZE)
                        return FRAME_ERROR;
                    frameData[dataIndex++] = ESC;
                }
                else if (byte == FLAG)
                {
                    // Invalid escape sequence, but this flag can synchronize a new frame.
                    dataIndex = 0;
                    escaped = FALSE;
                    state = FLAG_RCV;
                    break;
                }
                else
                {
                    dataIndex = 0;
                    escaped = FALSE;
                    state = START;
                    break;
                }
                escaped = FALSE;
            }
            else if (byte == ESC)
            {
                escaped = TRUE;
            }
            else if (byte == FLAG)
            {
                if (dataIndex < 1)
                {
                    // An I frame must contain at least BCC2.
                    state = FLAG_RCV;
                    break;
                }

                int dataSize = dataIndex - 1;
                unsigned char receivedBcc2 = frameData[dataIndex - 1];
                unsigned char expectedBcc2 = 0;

                for (int i = 0; i < dataSize; i++)
                {
                    expectedBcc2 ^= frameData[i];
                }

                if (receivedBcc2 != expectedBcc2)
                {
                    stats.bcc2Errors++;
                    return FRAME_BCC2_ERROR;
                }

                if (dataSize > MAX_PAYLOAD_SIZE)
                {
                    return FRAME_ERROR;
                }

                if (payload != NULL && dataSize > 0)
                {
                    memcpy(payload, frameData, dataSize);
                }
                if (payloadSize != NULL)
                {
                    *payloadSize = dataSize;
                }

                state = STOP_STATE;
            }
            else
            {
                if (dataIndex >= FRAME_BUFFER_SIZE)
                    return FRAME_ERROR;
                frameData[dataIndex++] = byte;
            }
            break;

        default:
            state = START;
            break;
        }
    }

    return FRAME_OK;
}

static int sendReceiverReady(int nextExpectedSequence)
{
    unsigned char control = (nextExpectedSequence == 0) ? C_RR0 : C_RR1;
    return sendSupervisionFrame(A_TX, control);
}

static int sendReject(int expectedSequence)
{
    unsigned char control = (expectedSequence == 0) ? C_REJ0 : C_REJ1;
    stats.rejSent++;
    return sendSupervisionFrame(A_TX, control);
}

/*
 * Handles frames that the receiver may legitimately see while it is not inside
 * llReceive(), notably retransmitted SET frames and duplicate I frames whose RR
 * was lost. Returns 1 if the frame was handled, 0 otherwise.
 */
static int handleReceiverSideRecoveryFrame(int frameResult,
                                           unsigned char address,
                                           unsigned char control)
{
    if (frameResult == FRAME_OK && address == A_TX && control == C_SET)
    {
        // The first UA may have been lost. Answer a retransmitted SET again.
        sendSupervisionFrame(A_TX, C_UA);
        return 1;
    }

    if ((frameResult == FRAME_OK || frameResult == FRAME_BCC2_ERROR) &&
        address == A_TX && (control == C_I0 || control == C_I1))
    {
        int receivedNs = (control == C_I0) ? 0 : 1;

        if (receivedNs != frameRxNum)
        {
            // Duplicate I frame: its previous RR was probably lost. Confirm it again.
            stats.duplicatesReceived++;
            sendReceiverReady(frameRxNum);
            return 1;
        }

        if (frameResult == FRAME_BCC2_ERROR)
        {
            // Corrupted new frame: explicitly request this sequence number again.
            sendReject(frameRxNum);
            return 1;
        }
    }

    return 0;
}

int llOpenTx(LinkLayer llParameters)
{
    connectionParameters = llParameters;
    frameTxNum = 0;
    memset(&stats, 0, sizeof(stats));

    if (openSerialPort(llParameters.serialPort, llParameters.baudRate) < 0)
    {
        return -1;
    }

    if (setupAlarm() < 0)
    {
        closeSerialPort();
        return -1;
    }

    int maxAttempts = llParameters.nRetransmissions + 1;

    for (int attempt = 0; attempt < maxAttempts; attempt++)
    {
        if (attempt > 0)
        {
            stats.retransmissions++;
            printf("Retransmitting SET (attempt %d/%d)\n", attempt + 1, maxAttempts);
        }
        else
        {
            printf("Sending SET\n");
        }

        if (sendSupervisionFrame(A_TX, C_SET) < 0)
        {
            closeSerialPort();
            return -1;
        }

        startAlarm();

        while (alarmEnabled)
        {
            unsigned char addr = 0, ctrl = 0;
            int res = readFrame(&addr, &ctrl, NULL, NULL);

            if (res == FRAME_TIMEOUT)
            {
                registerTimeout();
                break;
            }

            if (res == FRAME_ERROR)
            {
                stopAlarm();
                closeSerialPort();
                return -1;
            }

            if (res == FRAME_OK && addr == A_TX && ctrl == C_UA)
            {
                stopAlarm();
                printf("Connection established (SET -> UA)\n");
                return 0;
            }
        }

        stopAlarm();
    }

    printf("Connection failed after %d attempts.\n", maxAttempts);
    closeSerialPort();
    return -1;
}

int llOpenRx(LinkLayer llParameters)
{
    connectionParameters = llParameters;
    frameRxNum = 0;
    memset(&stats, 0, sizeof(stats));

    if (openSerialPort(llParameters.serialPort, llParameters.baudRate) < 0)
    {
        return -1;
    }

    if (setupAlarm() < 0)
    {
        closeSerialPort();
        return -1;
    }

    while (1)
    {
        unsigned char addr = 0, ctrl = 0;
        int res = readFrame(&addr, &ctrl, NULL, NULL);

        if (res == FRAME_ERROR)
        {
            closeSerialPort();
            return -1;
        }

        if (res == FRAME_OK && addr == A_TX && ctrl == C_SET)
        {
            if (sendSupervisionFrame(A_TX, C_UA) < 0)
            {
                closeSerialPort();
                return -1;
            }
            printf("Connection established (received SET, sent UA)\n");
            return 0;
        }
    }
}

int llSend(const unsigned char *buf, int bufSize)
{
    if (buf == NULL || bufSize < 0 || bufSize > MAX_PAYLOAD_SIZE)
    {
        return -1;
    }

    unsigned char frame[FRAME_BUFFER_SIZE];
    int idx = 0;
    unsigned char control = (frameTxNum == 0) ? C_I0 : C_I1;

    frame[idx++] = FLAG;
    frame[idx++] = A_TX;
    frame[idx++] = control;
    frame[idx++] = (unsigned char)(A_TX ^ control);

    unsigned char bcc2 = 0;
    for (int i = 0; i < bufSize; i++)
    {
        bcc2 ^= buf[i];
    }

    // Stuff the application packet and BCC2. The header and flags are not stuffed.
    for (int i = 0; i <= bufSize; i++)
    {
        unsigned char byte = (i < bufSize) ? buf[i] : bcc2;

        if (byte == FLAG || byte == ESC)
        {
            if (idx + 2 >= FRAME_BUFFER_SIZE)
                return -1;
            frame[idx++] = ESC;
            frame[idx++] = (unsigned char)(byte ^ ESC_XOR);
        }
        else
        {
            if (idx + 1 >= FRAME_BUFFER_SIZE)
                return -1;
            frame[idx++] = byte;
        }
    }

    frame[idx++] = FLAG;

    int maxAttempts = connectionParameters.nRetransmissions + 1;

    for (int attempt = 0; attempt < maxAttempts; attempt++)
    {
        if (attempt > 0)
        {
            stats.retransmissions++;
            printf("Retransmitting I frame N(s)=%d (attempt %d/%d)\n",
                   frameTxNum, attempt + 1, maxAttempts);
        }

        if (writeCompleteFrame(frame, idx) != idx)
        {
            return -1;
        }
        stats.iFramesSent++;

        startAlarm();
        int retryImmediately = FALSE;

        while (alarmEnabled)
        {
            unsigned char addr = 0, ctrl = 0;
            int res = readFrame(&addr, &ctrl, NULL, NULL);

            if (res == FRAME_TIMEOUT)
            {
                registerTimeout();
                break;
            }

            if (res == FRAME_ERROR)
            {
                stopAlarm();
                return -1;
            }

            if (res != FRAME_OK || addr != A_TX)
            {
                continue;
            }

            unsigned char expectedRr = (frameTxNum == 0) ? C_RR1 : C_RR0;
            unsigned char expectedRej = (frameTxNum == 0) ? C_REJ0 : C_REJ1;

            if (ctrl == expectedRr)
            {
                stopAlarm();
                frameTxNum = 1 - frameTxNum;
                return bufSize;
            }

            if (ctrl == expectedRej)
            {
                stats.rejReceived++;
                stopAlarm();
                retryImmediately = TRUE;
                break;
            }
        }

        stopAlarm();

        if (retryImmediately)
        {
            continue;
        }
    }

    return -1;
}

int llReceive(unsigned char *packet)
{
    if (packet == NULL)
    {
        return -1;
    }

    unsigned char payload[MAX_PAYLOAD_SIZE];

    while (1)
    {
        unsigned char addr = 0, ctrl = 0;
        int payloadSize = 0;
        int res = readFrame(&addr, &ctrl, payload, &payloadSize);

        if (res == FRAME_ERROR)
        {
            return -1;
        }

        if (handleReceiverSideRecoveryFrame(res, addr, ctrl))
        {
            continue;
        }

        if ((res == FRAME_OK || res == FRAME_BCC2_ERROR) &&
            addr == A_TX && (ctrl == C_I0 || ctrl == C_I1))
        {
            int receivedNs = (ctrl == C_I0) ? 0 : 1;

            if (res == FRAME_BCC2_ERROR)
            {
                // If this is the new frame, ask for it again. A corrupted duplicate
                // has already been handled above with RR.
                if (receivedNs == frameRxNum)
                {
                    sendReject(frameRxNum);
                }
                continue;
            }

            if (receivedNs == frameRxNum)
            {
                // New, correct frame: accept data and advance the expected sequence.
                stats.iFramesReceived++;
                memcpy(packet, payload, payloadSize);
                frameRxNum = 1 - frameRxNum;

                if (sendReceiverReady(frameRxNum) < 0)
                {
                    return -1;
                }

                return payloadSize;
            }

            // Correct duplicate: discard payload but repeat the acknowledgement.
            stats.duplicatesReceived++;
            if (sendReceiverReady(frameRxNum) < 0)
            {
                return -1;
            }
        }
    }
}

static void printTxStats(void)
{
    printf("\n=========================================\n");
    printf("       DATA LINK LAYER STATISTICS (TX)    \n");
    printf("=========================================\n");
    printf("  Total I-frame transmissions : %d\n", stats.iFramesSent);
    printf("  Total retransmissions       : %d\n", stats.retransmissions);
    printf("  Total timeouts              : %d\n", stats.timeouts);
    printf("  Total REJ received          : %d\n", stats.rejReceived);
    printf("=========================================\n\n");
}

static void printRxStats(void)
{
    printf("\n=========================================\n");
    printf("       DATA LINK LAYER STATISTICS (RX)    \n");
    printf("=========================================\n");
    printf("  Accepted I frames          : %d\n", stats.iFramesReceived);
    printf("  Duplicate I frames         : %d\n", stats.duplicatesReceived);
    printf("  BCC2 errors detected       : %d\n", stats.bcc2Errors);
    printf("  REJ sent                   : %d\n", stats.rejSent);
    printf("=========================================\n\n");
}

int llCloseTx(void)
{
    int maxAttempts = connectionParameters.nRetransmissions + 1;

    for (int attempt = 0; attempt < maxAttempts; attempt++)
    {
        if (attempt > 0)
        {
            stats.retransmissions++;
            printf("Retransmitting DISC (attempt %d/%d)\n", attempt + 1, maxAttempts);
        }

        if (sendSupervisionFrame(A_TX, C_DISC) < 0)
        {
            closeSerialPort();
            return -1;
        }

        startAlarm();

        while (alarmEnabled)
        {
            unsigned char addr = 0, ctrl = 0;
            int res = readFrame(&addr, &ctrl, NULL, NULL);

            if (res == FRAME_TIMEOUT)
            {
                registerTimeout();
                break;
            }

            if (res == FRAME_ERROR)
            {
                stopAlarm();
                closeSerialPort();
                return -1;
            }

            if (res == FRAME_OK && addr == A_RX && ctrl == C_DISC)
            {
                stopAlarm();

                // UA is a reply sent by the transmitter, therefore A = 0x01.
                if (sendSupervisionFrame(A_RX, C_UA) < 0)
                {
                    closeSerialPort();
                    return -1;
                }

                int closeResult = closeSerialPort();
                printTxStats();
                return closeResult;
            }
        }

        stopAlarm();
    }

    closeSerialPort();
    printTxStats();
    return -1;
}

int llCloseRx(void)
{
    unsigned char scratchPayload[MAX_PAYLOAD_SIZE];

    // Wait for the transmitter's DISC. While waiting, keep recovering from
    // duplicate SET/I frames in case the previous acknowledgement was lost.
    while (1)
    {
        unsigned char addr = 0, ctrl = 0;
        int scratchSize = 0;
        int res = readFrame(&addr, &ctrl, scratchPayload, &scratchSize);

        if (res == FRAME_ERROR)
        {
            closeSerialPort();
            return -1;
        }

        if (res == FRAME_OK && addr == A_TX && ctrl == C_DISC)
        {
            break;
        }

        handleReceiverSideRecoveryFrame(res, addr, ctrl);
    }

    // The receiver's DISC is itself protected by a timer while waiting for the
    // transmitter's final UA.
    int maxAttempts = connectionParameters.nRetransmissions + 1;

    for (int attempt = 0; attempt < maxAttempts; attempt++)
    {
        if (attempt > 0)
        {
            stats.retransmissions++;
            printf("Receiver retransmitting DISC (attempt %d/%d)\n",
                   attempt + 1, maxAttempts);
        }

        if (sendSupervisionFrame(A_RX, C_DISC) < 0)
        {
            closeSerialPort();
            return -1;
        }

        startAlarm();
        int resendDisc = FALSE;

        while (alarmEnabled)
        {
            unsigned char addr = 0, ctrl = 0;
            int scratchSize = 0;
            int res = readFrame(&addr, &ctrl, scratchPayload, &scratchSize);

            if (res == FRAME_TIMEOUT)
            {
                registerTimeout();
                break;
            }

            if (res == FRAME_ERROR)
            {
                stopAlarm();
                closeSerialPort();
                return -1;
            }

            if (res == FRAME_OK && addr == A_RX && ctrl == C_UA)
            {
                stopAlarm();
                int closeResult = closeSerialPort();
                printRxStats();
                return closeResult;
            }

            if (res == FRAME_OK && addr == A_TX && ctrl == C_DISC)
            {
                // Our previous DISC may have been lost. Send it again immediately.
                stopAlarm();
                resendDisc = TRUE;
                break;
            }

            handleReceiverSideRecoveryFrame(res, addr, ctrl);
        }

        stopAlarm();

        if (resendDisc)
        {
            continue;
        }
    }

    closeSerialPort();
    printRxStats();
    return -1;
}
