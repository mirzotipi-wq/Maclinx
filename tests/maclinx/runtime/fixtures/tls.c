/* Original C11 TLS object fixture. It is intentionally not linked into the
 * SDK-free executable: Darwin TLS requires a real runtime implementation of
 * __tlv_bootstrap, which this fixture does not provide or emulate.
 */

_Thread_local int maclinx_fixture_tls_initialized = 17;
_Thread_local int maclinx_fixture_tls_zero;

int maclinx_fixture_tls_increment(void)
{
    maclinx_fixture_tls_zero += 1;
    return maclinx_fixture_tls_initialized + maclinx_fixture_tls_zero;
}
