# idlib-hashing

Made by tools/api/api.py, see [README](README.md).

## neo/idlib/hashing/CRC32.cpp

- function `unsigned int CRC32_BlockChecksum( const void *data, int length )`
- function `void CRC32_FinishChecksum( unsigned int &crcvalue )`
- function `void CRC32_InitChecksum( unsigned int &crcvalue )` Calculates a checksum for a block of data using the CRC-32.
- function `void CRC32_Update( unsigned int &crcvalue, const byte data )`
- function `void CRC32_UpdateChecksum( unsigned int &crcvalue, const void *data, int length )`
- variable `static unsigned int[256] crctable` Table of CRC-32's of all single-byte values (made by make_crc_table)
- macro `#define CRC32_INIT_VALUE` CRC-32 Copyright (C) 1995-1998 Mark Adler
- macro `#define CRC32_XOR_VALUE` CRC-32 Copyright (C) 1995-1998 Mark Adler

## neo/idlib/hashing/MD4.cpp

- typedef `typedef struct MD4_CTX MD4_CTX` MD4 context.
- typedef `typedef unsigned char *POINTER` defines a generic pointer type
- typedef `typedef unsigned int UINT4` defines a four byte word
- typedef `typedef unsigned short UINT2` defines a two byte word
- function `static void Decode( UINT4 *output, const unsigned char *input, unsigned int len )` Decodes input (unsigned char) into output (UINT4). Assumes len is a multiple of 4.
- function `static void Encode( unsigned char *output, UINT4 *input, unsigned int len )` Encodes input (UINT4) into output (unsigned char). Assumes len is a multiple of 4.
- function `static void MD4_Transform( UINT4[4] state, const unsigned char[64] block )` MD4 basic transformation. Transforms state based on block.
- function `unsigned int MD4_BlockChecksum( const void *data, int length )` Calculates a checksum for a block of data using the MD4 message-digest algorithm.
- function `void MD4_Final( MD4_CTX *context, unsigned char[16] digest )` MD4 finalization. Ends an MD4 message-digest operation, writing the message digest and zeroizing the context.
- function `void MD4_Init( MD4_CTX *context )` MD4 initialization. Begins an MD4 operation, writing a new context.
- function `void MD4_Update( MD4_CTX *context, const unsigned char *input, unsigned int inputLen )` MD4 block update operation. Continues an MD4 message-digest operation, processing another message block, and updating the context.
- variable `static unsigned char[64] PADDING`
- macro `#define F(x, y, z)` F, G and H are basic MD4 functions.
- macro `#define FF(a, b, c, d, x, s)` Rotation is separate from addition to prevent recomputation
- macro `#define G(x, y, z)` F, G and H are basic MD4 functions.
- macro `#define GG(a, b, c, d, x, s)` Rotation is separate from addition to prevent recomputation
- macro `#define H(x, y, z)` F, G and H are basic MD4 functions.
- macro `#define HH(a, b, c, d, x, s)`
- macro `#define ROTATE_LEFT(x, n)` rotates x left n bits.
- macro `#define S11` Constants for MD4Transform routine.
- macro `#define S12` Constants for MD4Transform routine.
- macro `#define S13` Constants for MD4Transform routine.
- macro `#define S14`
- macro `#define S21`
- macro `#define S22`
- macro `#define S23`
- macro `#define S24`
- macro `#define S31`
- macro `#define S32`
- macro `#define S33`
- macro `#define S34`
- struct `struct MD4_CTX` MD4 context.
- member `UINT4[2] MD4_CTX::count` UINT4 state[4]; state (ABCD)
- member `UINT4[4] MD4_CTX::state`
- member `unsigned char[64] MD4_CTX::buffer` UINT4 count[2]; number of bits, modulo 2^64 (lsb first)

## neo/idlib/hashing/MD5.cpp

- typedef `typedef struct MD5_CTX MD5_CTX` MD5 context.
- function `unsigned int MD5_BlockChecksum( const void *data, int length )` Calculates a checksum for a block of data using the MD5 message-digest algorithm.
- function `void MD5_Final( MD5_CTX *ctx, unsigned char[16] digest )` MD5 finalization. Ends an MD5 message-digest operation, writing the message digest and zeroizing the context.
- function `void MD5_Init( MD5_CTX *ctx )` MD5 initialization. Begins an MD5 operation, writing a new context.
- function `void MD5_Transform( unsigned int[4] state, unsigned int[16] in )` The core of the MD5 algorithm, this alters an existing MD5 hash to reflect the addition of 16 longwords of new data. MD5Update blocks the data and converts bytes into longwords for this routine.
- function `void MD5_Update( MD5_CTX *ctx, const unsigned char *buf, unsigned int len )` MD5 block update operation. Continues an MD5 message-digest operation, processing another message block, and updating the context.
- macro `#define F1(x, y, z)` #define F1(x, y, z) (x & y | ~x & z)
- macro `#define F2(x, y, z)` #define F1(x, y, z) (x & y | ~x & z)
- macro `#define F3(x, y, z)` #define F1(x, y, z) (x & y | ~x & z)
- macro `#define F4(x, y, z)`
- macro `#define MD5STEP(f, w, x, y, z, data, s)` This is the central step in the MD5 algorithm.
- struct `struct MD5_CTX` MD5 context.
- member `unsigned char[64] MD5_CTX::in`
- member `unsigned int[2] MD5_CTX::bits`
- member `unsigned int[4] MD5_CTX::state`
