# Rdzen bez zaleznosci: ma sie kompilowac tez zwyklym cc na komputerze,
# patrz host/test.c.
idf_component_register(SRCS "flora_pilot.c" "flora_scan.c" "flora_area.c" "flora_tagfix.c"
                       INCLUDE_DIRS "include")
