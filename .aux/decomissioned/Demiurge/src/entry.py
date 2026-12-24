
if __name__ == "__main__":
    try:
        main()
    except BrokenPipeError:
        sys.stdout = None
    except (OSError, ValueError, TypeError, LookupError, ArithmeticError, re.error, csv.Error) as error:
        sys.exit(f"{NAME}: {error}")
