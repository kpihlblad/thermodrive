#!/usr/bin/env Rscript
# plot_results_ggplot.R — clean multi-panel plot of the fridge simulation

library(tidyverse)
library(patchwork)

data <- read_csv("data/simulation_data.csv", show_col_types = FALSE) %>%
  # Downsample: keep every 60th row (2 min steps from 2 s raw data)
  filter(row_number() %% 60 == 1)

# Mode colours
mode_colors <- c("NORMAL" = "#2ecc71", "FREEZE" = "#3498db",
                 "QUIET" = "#f39c12", "DEFROST" = "#e74c3c")

p1 <- ggplot(data, aes(x = time_h)) +
  geom_line(aes(y = T_top, colour = "Top"), linewidth = 0.4) +
  geom_line(aes(y = T_bottom, colour = "Bottom"), linewidth = 0.4) +
  geom_line(aes(y = T_evap, colour = "Evaporator"), linewidth = 0.4, alpha = 0.6) +
  geom_hline(yintercept = 3.0, linetype = "dashed", colour = "darkgreen", linewidth = 0.5) +
  geom_hline(yintercept = 0, linetype = "dotted", colour = "gray50", linewidth = 0.3) +
  scale_y_continuous(breaks = seq(-20, 30, 5)) +
  labs(y = "Temperature (°C)", colour = "Sensor") +
  theme_minimal() +
  theme(legend.position = "bottom")

p2 <- ggplot(data, aes(x = time_h)) +
  geom_step(aes(y = rpm), colour = "steelblue", linewidth = 0.5) +
  scale_y_continuous(breaks = c(0, 2000, 2500, 3000, 3500)) +
  labs(y = "RPM") +
  theme_minimal()

p3 <- ggplot(data, aes(x = time_h, y = power_W)) +
  geom_line(colour = "darkorange", linewidth = 0.4) +
  labs(y = "Power (W)", x = "Time (h)") +
  theme_minimal()

p4 <- ggplot(data, aes(x = time_h, y = mode, colour = mode)) +
  geom_point(size = 0.5, alpha = 0.6) +
  scale_colour_manual(values = mode_colors) +
  labs(y = "Mode") +
  theme_minimal() +
  theme(legend.position = "none")

combined <- (p1 / p2 / p3 / p4) +
  plot_annotation(
    title = "100 L Marine Fridge — closed-loop simulation (10 kg water load)",
    subtitle = "BD35F resistor-grid RPM · modes: NORMAL → FREEZE → QUIET → DEFROST → NORMAL"
  ) &
  theme(plot.title = element_text(size = 11),
        plot.subtitle = element_text(size = 9))

ggsave("plots/fridge_simulation_ggplot2.png", combined, width = 14, height = 10, dpi = 150)
print("ggplot2 figure saved to plots/fridge_simulation_ggplot2.png")
