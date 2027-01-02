menu "cXCP task configuration"

    config EXAMPLE_XCP_TASK_STACK_SIZE
        int "XCP core task stack size"
        range 2048 8192
        default 4096

    config EXAMPLE_XCP_TASK_PRIORITY
        int "XCP core task priority"
        range 1 24
        default 5

    config EXAMPLE_XCP_TL_TASK_STACK_SIZE
        int "XCP transport task stack size"
        range 2048 8192
        default 4096

    config EXAMPLE_XCP_TL_TASK_PRIORITY
        int "XCP transport task priority"
        range 1 24
        default 5

    config EXAMPLE_XCP_TERM_TASK_STACK_SIZE
        int "XCP terminal task stack size"
        range 1024 4096
        default 2048

    config EXAMPLE_XCP_TERM_TASK_PRIORITY
        int "XCP terminal task priority"
        range 1 24
        default 1

endmenu
