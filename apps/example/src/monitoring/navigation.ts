import { createNavigationContainerRef } from "@react-navigation/native";

import type { StackParamList } from "../types";

export const navigationRef = createNavigationContainerRef<StackParamList>();
