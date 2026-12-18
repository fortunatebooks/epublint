export type Archive = Uint8Array | ArrayBuffer;

export interface Options {
    accessibility?: boolean;
    dependencies?: boolean;
    /** May expose text from the publication. Defaults to false. */
    excerpts?: boolean;
}

export interface Finding {
    ID: string;
    severity: "FATAL" | "ERROR" | "WARNING" | "REVIEW";
    message: string;
    locations: { path: string; line?: number; column?: number; excerpt?: string }[];
    help?: string;
    reference?: string;
    targetPath?: string;
    targetId?: string;
    suggestion?: string;
}

export type CheckState = "complete" | "partial" | "skipped" | "disabled" | "notApplicable";

export interface Report {
    schemaVersion: 1;
    validation: {
        status: 0 | 1 | 2;
        complete: boolean;
        checks: Record<"archive" | "container" | "package" | "documents" | "stylesheets" |
            "media" | "references" | "accessibility", CheckState>;
        excluded?: { remote: number; obfuscated: number };
    };
    checker: {
        checkerName: string;
        checkerVersion: string;
        nError: number;
        nFatal: number;
        nWarning: number;
        nReview?: number;
        nAccessibilityError?: number;
        nAccessibilityWarning?: number;
        accessibility?: boolean;
        messagesTruncated?: boolean;
    };
    messages: Finding[];
    dependencies?: { paths: string[]; links: [number, number][]; truncated?: boolean };
}

export interface Result {
    status: 0 | 1 | 2;
    /** No errors found. Check complete as well before displaying a pass. */
    valid: boolean;
    complete: boolean;
    report: Report;
    cacheHits: number;
}

export interface Validator {
    validate(input: Archive, options?: Options): Result;
    reset(): void;
    close(): void;
}

export const MAX_BYTES: number;
export function validate(input: Archive, options?: Options): Promise<Result>;
export function createValidator(): Promise<Validator>;
