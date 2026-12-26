/* The two calls of mbedtls4.h that mbedTLS 4 has no equal for. */
#include "mbedtls4.h" /* first: it decides what the headers after it show */

#include <psa/crypto.h>

int foil_ssh_random_state;

int foil_ssh_random(void *state, unsigned char *out, size_t size)
{
    (void) state;
    return psa_generate_random(out, size) == PSA_SUCCESS ? 0 : -1;
}

/* As mbedTLS 3 did it: the x coordinate of their point times my number. */
int foil_ssh_ecdh_shared(mbedtls_ecp_group *group, mbedtls_mpi *secret, const mbedtls_ecp_point *theirs,
                         const mbedtls_mpi *mine, int (*random)(void *, unsigned char *, size_t), void *state)
{
    mbedtls_ecp_point product;
    mbedtls_ecp_point_init(&product);
    int result = mbedtls_ecp_check_pubkey(group, theirs);
    if (!result) result = mbedtls_ecp_mul(group, &product, mine, theirs, random, state);
    if (!result && mbedtls_ecp_is_zero(&product)) result = -1;
    if (!result) result = mbedtls_mpi_copy(secret, &product.MBEDTLS_PRIVATE(X));
    mbedtls_ecp_point_free(&product);
    return result;
}
