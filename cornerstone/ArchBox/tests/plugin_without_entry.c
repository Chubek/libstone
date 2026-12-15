#ifdef ARCHBOX_TEST_DATA_SYMBOL
int archbox_plugin_configure_v1;
#else
extern int archbox_test_plugin_anchor(void);

int archbox_test_require_dependency(void)
{
    return archbox_test_plugin_anchor();
}
#endif
