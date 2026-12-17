#include <inttypes.h>
#include <stdio.h>

extern int64_t mlvm_pgo_entry(int64_t input);

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("usage: call_pgo_amd64 TRAINING.tsv\n", stderr);
        return 2;
    }
    FILE *training = fopen(argv[1], "r");
    if (!training) {
        perror(argv[1]);
        return 1;
    }

    int status = 0;
    int saw_zero = 0;
    int saw_nonzero = 0;
    int64_t input, expected;
    int fields;
    while ((fields = fscanf(training, "%" SCNd64 " %" SCNd64, &input, &expected)) == 2) {
        saw_zero |= input == 0;
        saw_nonzero |= input != 0;
        const int64_t actual = mlvm_pgo_entry(input);
        if (actual != expected) {
            fprintf(stderr, "input %" PRId64 ": native returned %" PRId64
                            ", training returned %" PRId64 "\n", input, actual, expected);
            status = 1;
        }
    }
    if (fields != EOF || ferror(training) || !saw_zero || !saw_nonzero) {
        fputs("expected complete training results for both branches\n", stderr);
        status = 1;
    }
    fclose(training);
    return status;
}
