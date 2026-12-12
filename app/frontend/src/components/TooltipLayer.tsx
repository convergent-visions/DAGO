import React, { useSyncExternalStore } from "react";
import ToolTip from "./ToolTip";
import type { TooltipStore } from "../graph/tooltips/store";

type TooltipLayerProps = {
  store: TooltipStore;
  /** Starts the hand-off from a pinned tooltip to a native canvas drag. */
  onTooltipPointerDown: (index: number, event: React.PointerEvent) => void;
  onTooltipClick: (index: number) => void;
};

/**
 * Renders the pinned and hovered tooltips, subscribing to their store itself.
 *
 * Standing between MainApp and the tooltip positions is the whole point: the
 * positions change on every zoom frame and on pointer movement, and reading
 * them here keeps those updates from re-rendering the rest of the app.
 */
const TooltipLayer: React.FC<TooltipLayerProps> = ({
  store,
  onTooltipPointerDown,
  onTooltipClick,
}) => {
  const { pinned, hover } = useSyncExternalStore(store.subscribe, store.getSnapshot);

  return (
    <>
      {pinned.map((tooltip) => (
        <ToolTip
          key={tooltip.index}
          visible
          x={tooltip.x}
          y={tooltip.y}
          content={tooltip.content}
          onPointerDown={(event) => onTooltipPointerDown(tooltip.index, event)}
          onClick={() => onTooltipClick(tooltip.index)}
        />
      ))}

      {hover && (
        <ToolTip
          key={`hover-${hover.index}`}
          visible
          x={hover.x}
          y={hover.y}
          content={<strong>{hover.content}</strong>}
        />
      )}
    </>
  );
};

export default TooltipLayer;
