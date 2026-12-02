/* Original Maclinx metadata fixture. No SDK headers or external runtime calls.
 * The constructor's execution is a future guest test, not a build-time claim.
 */

int maclinx_fixture_bias = 5;
int maclinx_fixture_library_initialized;

__attribute__((constructor))
static void initialize_library(void)
{
    maclinx_fixture_library_initialized = 1;
}

int maclinx_fixture_transform(int input)
{
    return input * 2 + maclinx_fixture_bias;
}
