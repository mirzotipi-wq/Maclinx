/* Original Maclinx metadata fixture; all imports refer to synthetic libraries.
 * Build/inspection does not establish constructor execution or weak binding.
 */

extern int maclinx_fixture_bias;
extern int maclinx_fixture_library_initialized;
extern int maclinx_fixture_optional __attribute__((weak_import));

static int executable_initialized;

__attribute__((constructor))
static void initialize_executable(void)
{
    executable_initialized = 3;
}

int main(void)
{
    int total = maclinx_fixture_bias + maclinx_fixture_library_initialized
                + executable_initialized;
    if (&maclinx_fixture_optional)
        total += maclinx_fixture_optional;
    return total == (&maclinx_fixture_optional ? 16 : 9) ? 0 : 1;
}
