# Rdzen bez zaleznosci: ma sie kompilowac tez zwyklym cc na komputerze,
# patrz host/test.c. Partycja i blokada sa w hub/main/hub_spool.c.
idf_component_register(SRCS "flora_spool.c"
                       INCLUDE_DIRS "include")
