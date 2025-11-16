SET(SOURCES ui_Screen1.c
    ui.c
    ui_comp_hook.c
    ui_helpers.c
    fonts/ui_font_Inter_16.c
    fonts/ui_font_Inter_38.c
    fonts/ui_font_Inter_36.c
    fonts/ui_font_Inter_34.c
    fonts/ui_font_Inter_18.c
    fonts/ui_font_Inter_20.c
    fonts/ui_font_Inter_22.c
    fonts/ui_font_Inter_24.c
    fonts/ui_font_Inter_26.c)

add_library(ui ${SOURCES})
