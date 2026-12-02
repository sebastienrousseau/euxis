# Feature Development Workflow

> **Status (2026-12-02):** euxis has no command that runs one named agent. The `euxis <agent> "<task>"` lines on this page show a planned interface and do not run today. Agents run inside `euxis squad deploy`, `euxis combo run` and the verification playbooks behind `euxis check`, `triage` and `review`.

**From idea to shipped feature.**

This guide walks you through building a new feature with Euxis, from initial design to production deployment.

---

## When to Use This Workflow

- Building a new feature from scratch
- Adding significant functionality to an existing system
- Implementing a feature that spans multiple components

---

## The Process

```
Design → Plan → Implement → Test → Review → Ship
```

---

## Step 1: Design the Architecture

Start with the big picture. Don't write code yet.

```text
euxis architect "Design a notification system that supports email, SMS, and push notifications"
```

The architect will:
- Identify components and boundaries
- Define interfaces between systems
- Surface architectural decisions you need to make

For complex features, get the full strategic view:

```bash
euxis combo run envision "Design user notification preferences with multi-channel support"
```

The Envision combo runs: `deep-researcher → planner → architect → evangelist → reviewer`

This gives you scope, structure, communication clarity, and quality validation.

✅ **Checkpoint:** You have a clear architecture with defined interfaces.

---

## Step 2: Plan the Implementation

Break the design into actionable tasks.

```text
euxis planner "Break down the notification system into implementation tasks"
```

The planner will:
- Sequence tasks by dependency
- Identify parallelizable work
- Flag risks and unknowns

✅ **Checkpoint:** You have a prioritized task list.

---

## Step 3: Implement Components

Build each component with focused agents.

```text
# Core logic
euxis debugger "Implement the notification dispatcher that routes to email/SMS/push providers"

# Database schema
euxis architect "Design the database schema for storing notification preferences"

# API endpoints
euxis debugger "Implement REST endpoints for managing notification preferences"
```

For infrastructure work:

```text
euxis automaton "Set up the notification service with Docker and CI/CD pipeline"
```

✅ **Checkpoint:** Core functionality implemented.

---

## Step 4: Add Tests

Write tests as you build, not after.

```text
euxis tester "Write unit tests for the notification dispatcher"
euxis tester "Write integration tests for the notification preference API"
```

For comprehensive coverage:

```text
euxis inspector "Create E2E tests for the complete notification flow"
```

✅ **Checkpoint:** Test coverage for all new code.

---

## Step 5: Review and Refine

Get fresh eyes on your implementation.

```text
euxis reviewer "Review the notification system implementation for quality and correctness"
```

Check for security issues:

```text
euxis pentester "Security review of the notification system"
```

Optimize performance:

```text
euxis optimizer "Profile and optimize the notification dispatcher for high throughput"
```

✅ **Checkpoint:** Code reviewed, secured, and optimized.

---

## Step 6: Document

Write documentation that helps users and future developers.

```text
euxis writer "Document the notification system API for developers"
euxis writer "Create a user guide for notification preferences"
```

✅ **Checkpoint:** Documentation complete.

---

## Step 7: Ship It

Prepare for release.

```bash
# Pre-release verification
euxis playbook run verify-everything "Notification system v1.0" --dry-run

# Full release
euxis playbook run zero-to-one "Launch notification system"
```

The Zero to One playbook executes: `Vision → Build → Quality → Growth`

✅ **Checkpoint:** Feature shipped and announced.

---

## Quick Reference

| Task | Command |
|------|---------|
| Architecture design | architect agent: `"<feature>"` |
| Full strategic design | `euxis-combo run envision "<feature>"` |
| Implementation planning | planner agent: `"<breakdown>"` |
| Code implementation | debugger agent: `"<implement>"` |
| Infrastructure setup | automaton agent: `"<setup>"` |
| Unit/integration tests | tester agent: `"<tests>"` |
| E2E tests | inspector agent: `"<e2e>"` |
| Code review | reviewer agent: `"<review>"` |
| Security review | pentester agent: `"<security>"` |
| Documentation | writer agent: `"<docs>"` |
| Release | `euxis-playbook run zero-to-one "<feature>"` |

---

## Coordination Patterns

### Solo Development

For small features, work with individual agents:

```text
euxis architect "Design it"
euxis debugger "Build it"
euxis tester "Test it"
euxis reviewer "Review it"
```

### Team Coordination

For larger features, use squads and playbooks:

```bash
# Strategic planning
euxis squad deploy vision "Define the product roadmap for Q2"

# Parallel implementation
euxis squad deploy build "Implement the notification system"

# Quality assurance
euxis squad deploy quality "Pre-release audit"

# Launch
euxis squad deploy growth "Announce the new feature"
```

### End-to-End Pipeline

For complete feature development:

```bash
euxis playbook run zero-to-one "Build and launch notification system"
```

---

## Common Patterns

### Adding an API Endpoint

```text
euxis architect "Design REST API for user preferences"
euxis debugger "Implement the endpoint with validation"
euxis tester "Write API tests with edge cases"
euxis writer "Add to API documentation"
```

### Building a UI Component

```text
euxis designer "Design the notification settings page"
euxis debugger "Implement the React component"
euxis animator "Add loading states and transitions"
euxis interactor "Implement keyboard navigation"
```

### Database Migration

```text
euxis architect "Design schema for notification history"
euxis maintainer "Create migration with rollback support"
euxis tester "Test migration on copy of production data"
```

---

*Euxis v0.0.19 · Build something that matters.*
