"use client";

import {
  createContext,
  useContext,
  useState,
  type Dispatch,
  type FC,
  type ReactNode,
} from "react";

type Hot = string[] | undefined;

const HotContext = createContext<Hot>(undefined);
const SetHotContext = createContext<Dispatch<Hot>>(() => {});

/** The strokes the pointer is over a reading of, if any. */
export const useHotStrokes = () => useContext(HotContext);
export const useSetHotStrokes = () => useContext(SetHotContext);

interface Props {
  children: ReactNode;
}

/** Shares hovered strokes between the readings and the drawn page. */
export const HotStrokes: FC<Props> = ({ children }) => {
  const [hot, setHot] = useState<Hot>();
  return (
    <SetHotContext value={setHot}>
      <HotContext value={hot}>{children}</HotContext>
    </SetHotContext>
  );
};
