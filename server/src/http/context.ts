// What the routes need (Dependency Inversion: routes see services, not storage details).

import type { AccountService } from "../auth/accountService.js";
import type { ActiveSession, SessionService } from "../auth/sessionService.js";
import type { SignInFlow } from "../auth/signInFlow.js";
import type { SignInService } from "../auth/signInService.js";
import type { Config } from "../config.js";
import type { Store } from "../repositories/store.js";
import type { BlobService } from "../services/blobService.js";
import type { BuildService } from "../services/buildService.js";
import type { EngineVersionService } from "../services/engineVersionService.js";
import type { ProjectService } from "../services/projectService.js";
import type { SaveService } from "../services/saveService.js";

export interface AppContext {
    config: Config;
    store: Store;
    signIn: SignInService | null; // null: not configured
    signInFlow: SignInFlow;
    accounts: AccountService;
    sessions: SessionService;
    projects: ProjectService;
    saves: SaveService;
    engines: EngineVersionService;
    blobs: BlobService;
    builds: BuildService;
    ready: () => Promise<boolean>; // database reachable (health check)
}

declare module "fastify" {
    interface FastifyRequest {
        auth: ActiveSession | null;
        authUnknown: boolean; // the sign-in service cannot tell now whether the session still holds
    }
}

export const SESSION_COOKIE = "vt_session";
