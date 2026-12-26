/*
 * Put in front of every libssh2 source file. libssh2 is half way to mbedTLS 4: hashing
 * and random numbers go through PSA, the rest still uses the older calls. Those are all
 * still inside mbedTLS 4, behind "private" headers, apart from the few replaced below.
 * Remove this file once a libssh2 release builds on mbedTLS 4 by itself.
 *
 * Loading a private key from a file is not carried over, so logging in with a key instead
 * of a password fails cleanly.
 */
#pragma once

#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include <mbedtls/build_info.h>
#include <mbedtls/pk.h>
#include <mbedtls/private/bignum.h>
#include <mbedtls/private/cipher.h>
#include <mbedtls/private/ecdsa.h>
#include <mbedtls/private/ecp.h>
#include <mbedtls/private/gcm.h>
#include <mbedtls/private/rsa.h>

/* Key agreement on the NIST curves is there, under PSA names; libssh2 looks for the old one. */
#ifndef MBEDTLS_ECDH_C
#define MBEDTLS_ECDH_C
#endif

/* Random numbers come from PSA; the generator object of mbedTLS 3 is gone. */
int foil_ssh_random(void *state, unsigned char *out, size_t size);
extern int foil_ssh_random_state;
#define mbedtls_ctr_drbg_random foil_ssh_random
#define mbed_ctr_drbg foil_ssh_random_state

/* The shared secret of a key agreement, which mbedTLS 4 offers only through PSA keys. */
int foil_ssh_ecdh_shared(mbedtls_ecp_group *group, mbedtls_mpi *secret, const mbedtls_ecp_point *theirs,
                         const mbedtls_mpi *mine, int (*random)(void *, unsigned char *, size_t), void *state);
#define mbedtls_ecdh_compute_shared foil_ssh_ecdh_shared

/* Parsing a key no longer takes a random source, and what kind of key came out can no
   longer be asked: every key file is turned down. */
#define mbedtls_pk_parse_key(pk, key, size, password, password_size, random, state) \
    (mbedtls_pk_parse_key)(pk, key, size, password, password_size)
#define mbedtls_pk_parse_keyfile(pk, path, password, random, state) (mbedtls_pk_parse_keyfile)(pk, path, password)
#define MBEDTLS_PK_RSA 1
#define MBEDTLS_PK_ECKEY 2
#define mbedtls_pk_get_type(pk) 0
#define mbedtls_pk_rsa(pk) ((mbedtls_rsa_context *) 0)
#define mbedtls_pk_ec(pk) ((mbedtls_ecp_keypair *) 0)
