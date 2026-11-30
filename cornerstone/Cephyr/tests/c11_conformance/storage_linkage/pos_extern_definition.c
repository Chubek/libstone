/* C11 6.2.2p4: for an identifier declared with extern in scope where a prior
 * declaration is visible, the linkage is that of the prior declaration. */
extern int g;
int g = 3;

int main(void) {
    return g - 3;
}
